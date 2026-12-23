#include "lunebar/app/commands.hpp"

#include "lunebar/bridge/ipc.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/ui/bars.hpp"

#include <unistd.h>
#include <utility>

namespace lunebar::app {

namespace {

using bridge::IpcHandlers;
using contract::Value;
using contract::ValueArray;
using ipc::Json;
using ipc::Reply;

constexpr auto kNoConfig = "no config is running";

// The word `index` of `request`'s arguments, or why it is none.
std::expected<std::optional<std::string_view>, std::string> word(const ipc::Request& request,
                                                                 std::size_t index) {
    if (index >= request.args.size()) {
        return std::nullopt;
    }
    const auto& arg = request.args[index];
    if (!arg.is_string()) {
        return std::unexpected("bar: not a word");
    }
    return arg.get_ref<const std::string&>();
}

std::expected<std::optional<std::string_view>, std::string> output_of(const ipc::Request& request) {
    const auto found = request.options.find("output");
    if (found == request.options.end()) {
        return std::nullopt;
    }
    if (!found->is_string()) {
        return std::unexpected("bar: --output is a connector name");
    }
    return found->get_ref<const std::string&>();
}

} // namespace

Commands::Commands(core::Scheduler& scheduler, App& app, CommandFacts facts)
    : scheduler_(scheduler), app_(app), facts_(std::move(facts)), started_(scheduler.now()) {
}

core::Task<Reply> Commands::answer(ipc::Request request, std::stop_token stop) {
    const auto& command = request.command;
    if (command == "open" || command == "close" || command == "toggle") {
        co_return co_await dropdown(std::move(request), stop);
    }
    if (command == "bar") {
        co_await after_reload(stop);
        co_return bar(request);
    }
    if (command == "call") {
        co_return co_await call(std::move(request), stop);
    }
    if (command == "reload") {
        co_return co_await reload(stop);
    }
    if (command == "quit") {
        quitting_ = true;
        co_return Json();
    }
    if (command == "info") {
        co_return info();
    }
    if (command == "outputs") {
        co_return outputs();
    }
    if (command == "services") {
        co_return co_await services(stop);
    }
    co_return std::unexpected("unknown command '" + command + "'");
}

core::Task<Reply> Commands::dropdown(ipc::Request request, std::stop_token stop) {
    co_await after_reload(stop);
    const auto runtime = app_.active();
    if (!runtime) {
        co_return std::unexpected(kNoConfig);
    }
    const Value name = request.args.empty() ? Value() : ipc::from_json(request.args.front());
    auto answer = co_await runtime->bridge->ipc().call(
        IpcHandlers::Kind::Command, request.command,
        ValueArray{name, ipc::from_json(request.options)}, stop);
    if (!answer) {
        co_return std::unexpected(std::move(answer.error()));
    }
    co_return Json();
}

core::Task<Reply> Commands::call(ipc::Request request, std::stop_token stop) {
    const auto runtime = app_.active();
    if (!runtime) {
        co_return std::unexpected(kNoConfig);
    }
    if (request.args.empty()) {
        co_return Json(runtime->bridge->ipc().names());
    }
    if (!request.args.front().is_string()) {
        co_return std::unexpected("call: the handler's name is a string");
    }
    ValueArray args;
    for (const auto& arg : request.args | std::views::drop(1)) {
        args.push_back(ipc::from_json(arg));
    }
    auto answer = co_await runtime->bridge->ipc().call(
        IpcHandlers::Kind::Handler, request.args.front().get<std::string>(), std::move(args), stop);
    if (!answer) {
        co_return std::unexpected(std::move(answer.error()));
    }
    co_return ipc::to_json(*answer);
}

core::Task<Reply> Commands::services(std::stop_token stop) {
    auto all = ipc::to_json(facts_.services());
    if (!all.is_array()) {
        co_return Json();
    }
    if (const auto runtime = app_.active()) {
        // A config that has no `custom_services` command has nothing to add.
        const auto more = co_await runtime->bridge->ipc().call(IpcHandlers::Kind::Command,
                                                               "custom_services", {}, stop);
        if (more) {
            if (const auto extra = ipc::to_json(*more); extra.is_array()) {
                all.insert(all.end(), extra.begin(), extra.end());
            }
        }
    }
    co_return all;
}

Reply Commands::bar(const ipc::Request& request) {
    const auto action =
        word(request, 0).and_then([](const auto& first) { return core::parse_hide_action(first); });
    const auto name = word(request, 1);
    const auto output = output_of(request);
    if (!action) {
        return std::unexpected(action.error());
    }
    if (!name) {
        return std::unexpected(name.error());
    }
    if (!output) {
        return std::unexpected(output.error());
    }
    if (const auto applied = app_.hide_bars(*action, *name, *output); !applied) {
        return std::unexpected(applied.error());
    }
    return Json();
}

core::Task<Reply> Commands::reload(std::stop_token stop) {
    // A reload may finish before `reload` returns: the config runs on the spot.
    const auto before = reloads_;
    app_.reload();
    const auto error = reloads_ != before ? last_reload_ : co_await next_reload(stop);
    if (error) {
        co_return std::unexpected(*error);
    }
    co_return Json();
}

core::Task<void> Commands::after_reload(std::stop_token stop) {
    if (app_.is_reloading()) {
        // How it went is the `reload` command's to report.
        (void)co_await next_reload(stop);
    }
}

core::Task<Commands::Outcome> Commands::next_reload(std::stop_token stop) {
    return core::await_callback<Outcome>(
        scheduler_, std::move(stop),
        [waiters = waiters_](core::Completion<Outcome> done) -> std::move_only_function<void()> {
            const auto id = waiters->next++;
            waiters->waiting.emplace(id, std::move(done));
            return [weak = std::weak_ptr(waiters), id] {
                if (const auto alive = weak.lock()) {
                    alive->waiting.erase(id);
                }
            };
        });
}

void Commands::reloaded(const std::expected<void, std::string>& result) {
    const Outcome error = result ? Outcome() : Outcome(result.error());
    ++reloads_;
    last_reload_ = error;
    for (auto& [id, done] : std::exchange(waiters_->waiting, {})) {
        done.set_value(error);
    }
}

Json Commands::info() const {
    const auto uptime =
        std::chrono::duration_cast<std::chrono::seconds>(scheduler_.now() - started_);
    Json info = Json::object();
    info["version"] = facts_.version;
    info["pid"] = ::getpid();
    info["uptime_s"] = uptime.count();
    info["config_dir"] = facts_.config_dir;
    info["socket"] = facts_.socket;
    info["backend"] = facts_.backend();
    info["caps"] = facts_.caps();
    info["log_level"] = facts_.log_level;
    return info;
}

Json Commands::outputs() const {
    auto outputs = ipc::to_json(ui::describe_outputs());
    for (auto& output : outputs) {
        Json bars = Json::array();
        for (const auto& bar : app_.bars_on(output.value("connector", ""))) {
            bars.push_back({{"name", bar.name}, {"visible", bar.visible}});
        }
        output["bars"] = std::move(bars);
    }
    return outputs;
}

} // namespace lunebar::app
