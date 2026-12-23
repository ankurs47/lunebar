#include "lunebar/services/compositor/sway/sway.hpp"

#include "lunebar/core/async_op.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/services/compositor/sway/messages.hpp"
#include "lunebar/services/compositor/sway/requests.hpp"

#include <nlohmann/json.hpp>

#include <format>

namespace lunebar::services::compositor::sway {

namespace {

constexpr std::string_view kTarget = "compositor";
constexpr std::string_view kNoSocket = "SWAYSOCK isn't set";

std::expected<void, std::string> subscribed(const Message& reply) {
    const auto json = nlohmann::json::parse(reply.payload, nullptr, false);
    if (reply.kind == kSubscribe && json.is_object() && json.value("success", false)) {
        return {};
    }
    return std::unexpected(std::format("sway refused the subscription: {}", reply.payload));
}

core::Task<void> run_command(core::Scheduler& scheduler, core::SocketConnector& connector,
                             std::string socket, std::string line, std::stop_token stop) {
    std::vector<Request> requests;
    requests.push_back({.kind = kRunCommand, .payload = std::move(line)});
    const auto replies =
        co_await ask(scheduler, connector, std::move(socket), std::move(requests), std::move(stop));
    if (const auto result = outcome(replies.front()); !result) {
        throw core::Error::failed(result.error());
    }
}

} // namespace

Caps ipc_caps() {
    return Caps({Cap::Workspaces, Cap::Windows, Cap::WindowWorkspaces, Cap::MoveWindows,
                 Cap::Urgent, Cap::Fullscreen, Cap::KeyboardLayout, Cap::Modes,
                 Cap::PowerOffMonitors, Cap::Quit});
}

Live::Live(core::Scheduler& scheduler, core::SocketConnector& connector, std::string socket,
           Items& items)
    : scheduler_(scheduler), connector_(connector), socket_(std::move(socket)), items_(items),
      refetcher_(scheduler,
                 {.backend = "sway",
                  .fetch = [this](std::stop_token stop) { return fetch(std::move(stop)); },
                  .set = [this](Snapshot snapshot) { state_.set(std::move(snapshot)); },
                  .publish = [this] { publish(); }}) {
}

core::Task<Snapshot> Live::fetch(std::stop_token stop) {
    std::vector<Request> requests;
    requests.reserve(kQueries.size());
    for (const auto query : kQueries) {
        requests.push_back({.kind = query, .payload = ""});
    }
    co_return Snapshot::parse(
        co_await ask(scheduler_, connector_, socket_, std::move(requests), std::move(stop)));
}

core::Task<void> Live::listen(std::stop_token stop) {
    co_await core::await_callback<void>(
        scheduler_, std::move(stop),
        [&](const core::Completion<void>& done) -> std::move_only_function<void()> {
            events_ = connector_.connect(
                socket_, {.on_ready =
                              [done, path = socket_](std::optional<std::string> error) {
                                  if (error) {
                                      done.set_error(core::Error::failed(
                                          std::format("can't connect to {}: {}", path, *error)));
                                  }
                              },
                          .on_data = [this, done](std::string_view chunk) { read(chunk, done); },
                          .on_end =
                              [this, done](const std::optional<std::string>& error) {
                                  const auto why = error.value_or("sway closed the connection");
                                  done.set_error(core::Error::failed(why));
                                  if (subscribed_) {
                                      core::log_warn(kTarget, "sway event stream ended: {}", why);
                                  }
                              }});
            events_->write(frame(kSubscribe, kEvents));
            return [this] { events_.reset(); };
        });
}

void Live::read(std::string_view chunk, const core::Completion<void>& subscription) {
    if (broken_) {
        return;
    }
    auto messages = frames_.push(chunk);
    if (!messages) {
        // The bytes can't be framed again: the stream is over, as if Sway had closed it.
        broken_ = true;
        core::log_warn(kTarget, "sway event stream ended: {}", messages.error());
        subscription.set_error(core::Error::failed(messages.error()));
        return;
    }
    if (!subscribed_ && !messages->empty()) {
        const auto reply = subscribed(messages->front());
        subscribed_ = reply.has_value();
        messages->erase(messages->begin());
        if (reply) {
            subscription.set_done();
        } else {
            subscription.set_error(core::Error::failed(reply.error()));
        }
    }
    if (subscribed_) {
        apply(*messages);
    }
}

void Live::apply(const std::vector<Message>& messages) {
    bool changed = false;
    bool stale = false;
    for (const auto& message : messages) {
        if (const auto event = event_of(message)) {
            const auto in_place = state_.apply(*event);
            changed = changed || in_place;
            stale = stale || !in_place;
        }
    }
    refetcher_.events_applied(changed, stale);
}

void Live::publish() {
    Lists lists;
    lists.workspaces = state_.workspaces();
    lists.windows = state_.windows();
    lists.keyboard_layouts = state_.keyboard_layouts();
    lists.mode = state_.mode();
    items_.publish(std::move(lists));
}

Sway::Sway(core::Scheduler& scheduler, core::SocketConnector& connector,
           std::optional<std::string> socket)
    : scheduler_(scheduler), connector_(connector), socket_(std::move(socket)) {
}

core::Task<Caps> Sway::start(Wayland /*wayland*/, Items& items, std::stop_token stop) {
    co_await connect(items, std::move(stop));
    co_return ipc_caps();
}

core::Task<void> Sway::connect(Items& items, std::stop_token stop) {
    if (!socket_) {
        throw core::Error::failed(std::string(kNoSocket));
    }
    auto live = std::make_unique<Live>(scheduler_, connector_, *socket_, items);
    // Events from here on aren't missed: the snapshot comes after the subscription.
    co_await live->listen(stop);
    co_await live->first_snapshot(stop);
    live_ = std::move(live);
}

std::expected<void, std::string> Sway::run(const Command& command) {
    if (!socket_) {
        return std::unexpected(std::string(kNoSocket));
    }
    auto line = request(command, [this](const std::string& id) {
        return live_ ? live_->workspace_name(id) : std::nullopt;
    });
    if (!line) {
        return std::unexpected(std::move(line).error());
    }
    commands_.spawn(
        [](std::stop_token stop, Sway* self, std::string name,
           std::string text) -> core::Task<void> {
            try {
                co_await run_command(self->scheduler_, self->connector_, *self->socket_,
                                     std::move(text), std::move(stop));
            } catch (const core::Error& error) {
                if (error.kind() != core::ErrorKind::Cancelled) {
                    core::log_warn(kTarget, "{}: {}", name, error.what());
                }
            }
        },
        this, std::string(command.name()), *std::move(line));
    return {};
}

void Sway::stop() {
    live_.reset();
}

} // namespace lunebar::services::compositor::sway
