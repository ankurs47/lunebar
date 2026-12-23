#include "lunebar/bridge/ipc.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/async_op.hpp"
#include "lunebar/core/error.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <ranges>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;
using contract::bindings::EventEmitter;

using Emitters = std::map<std::string, std::shared_ptr<EventEmitter>, std::less<>>;

struct IpcHandlers::State {
    struct Pending {
        std::string name;
        core::Completion<Value> done;
    };

    Emitters handlers;
    Emitters commands;
    std::map<std::uint32_t, Pending> pending;
    std::uint32_t last_request = 0;

    Emitters& table(Kind kind) { return kind == Kind::Handler ? handlers : commands; }
};

namespace {

using State = IpcHandlers::State;

// A registration that goes with its handle: freeing the handle frees the name.
class Registration final : public contract::Resource {
public:
    Registration(std::weak_ptr<State> state, IpcHandlers::Kind kind, std::string name)
        : state_(std::move(state)), kind_(kind), name_(std::move(name)) {}
    ~Registration() override {
        if (const auto state = state_.lock()) {
            state->table(kind_).erase(name_);
        }
    }
    Registration(const Registration&) = delete;
    Registration& operator=(const Registration&) = delete;

    [[nodiscard]] std::string_view kind() const noexcept override { return "ipc"; }

private:
    std::weak_ptr<State> state_;
    IpcHandlers::Kind kind_;
    std::string name_;
};

bool is_name(std::string_view name) {
    return !name.empty() && std::ranges::all_of(name, [](char each) {
        return (each >= 'a' && each <= 'z') || (each >= '0' && each <= '9') || each == '_';
    });
}

std::string no_handler(std::string_view name, const std::vector<std::string>& known) {
    if (known.empty()) {
        return std::format("no handler named '{}'; the config registers none (bar.ipc.on)", name);
    }
    std::string list;
    for (const auto& each : known) {
        list += list.empty() ? each : ", " + each;
    }
    return std::format("no handler named '{}'; handlers: {}", name, list);
}

// Gives JS the request and waits for its `ipc_reply`. Parameters are by value: this outlives the
// call that made it.
core::Task<Value> ask(core::Scheduler& scheduler, std::shared_ptr<State> state,
                      std::shared_ptr<EventEmitter> to, std::string name, contract::ValueArray args,
                      std::stop_token stop) {
    co_return co_await core::await_callback<Value>(
        scheduler, std::move(stop),
        [state = std::move(state), to = std::move(to), name = std::move(name),
         args = std::move(args)](const core::Completion<Value>& done) {
            const auto request = ++state->last_request;
            state->pending.emplace(request, State::Pending{.name = name, .done = done});
            to->emit("call",
                     Value::object({{"request", Value(request)}, {"args", Value::array(args)}}));
            return [weak = std::weak_ptr(state), request] {
                if (const auto alive = weak.lock()) {
                    alive->pending.erase(request);
                }
            };
        });
}

} // namespace

IpcHandlers::IpcHandlers(core::Scheduler& scheduler)
    : scheduler_(scheduler), state_(std::make_shared<State>()) {
}

IpcHandlers::~IpcHandlers() = default;

Value IpcHandlers::ipc_reply(std::uint32_t request, bool ok, const Value& value) {
    const auto found = state_->pending.find(request);
    if (found == state_->pending.end()) {
        return {};
    }
    const auto done = found->second.done;
    state_->pending.erase(found);
    if (ok) {
        done.set_value(value);
    } else {
        const auto text = value.as_str();
        done.set_error(core::Error::failed(text ? std::string(*text) : "the handler failed"));
    }
    return {};
}

std::unique_ptr<contract::Resource> IpcHandlers::ipc_on(std::string name, EventEmitter events) {
    if (!is_name(name)) {
        throw HostError::invalid(std::format(
            "bar.ipc.on: '{}' isn't a name: use letters, digits and _ (snake_case)", name));
    }
    if (state_->handlers.contains(name)) {
        throw HostError::invalid(std::format("bar.ipc.on: '{}' already has a handler", name));
    }
    state_->handlers.emplace(name, std::make_shared<EventEmitter>(std::move(events)));
    return std::make_unique<Registration>(state_, Kind::Handler, std::move(name));
}

std::unique_ptr<contract::Resource> IpcHandlers::ipc_command(std::string command,
                                                             EventEmitter events) {
    if (state_->commands.contains(command)) {
        throw HostError::invalid(std::format("bar.ipc.on: '{}' already has a handler", command));
    }
    state_->commands.emplace(command, std::make_shared<EventEmitter>(std::move(events)));
    return std::make_unique<Registration>(state_, Kind::Command, std::move(command));
}

std::vector<std::string> IpcHandlers::names() const {
    const auto keys = std::views::keys(state_->handlers);
    return {keys.begin(), keys.end()};
}

core::Task<IpcAnswer> IpcHandlers::call(Kind kind, std::string name, contract::ValueArray args,
                                        std::stop_token stop) {
    const auto found = state_->table(kind).find(name);
    if (found == state_->table(kind).end()) {
        co_return std::unexpected(
            kind == Kind::Handler
                ? no_handler(name, names())
                : std::format("'{}' has no answer in this config's runtime", name));
    }
    try {
        co_return co_await core::within(
            scheduler_, kAnswerLimit, stop,
            [&scheduler = scheduler_, state = state_, to = found->second, name,
             args = std::move(args)](std::stop_token child) {
                return ask(scheduler, state, to, name, args, std::move(child));
            });
    } catch (const core::Error& error) {
        switch (error.kind()) {
        case core::ErrorKind::Cancelled:
            throw;
        case core::ErrorKind::TimedOut:
            co_return std::unexpected(
                std::format("'{}' didn't answer within {} s", name, kAnswerLimit.count()));
        default:
            co_return std::unexpected(std::string(error.what()));
        }
    }
}

void IpcHandlers::abandon() {
    for (const auto& [request, pending] : std::exchange(state_->pending, {})) {
        pending.done.set_error(core::Error::failed(
            std::format("'{}' was dropped before it answered (a reload?)", pending.name)));
    }
}

} // namespace lunebar::bridge
