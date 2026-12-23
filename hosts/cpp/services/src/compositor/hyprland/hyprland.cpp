#include "lunebar/services/compositor/hyprland/hyprland.hpp"

#include "lunebar/core/async_op.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/services/compositor/hyprland/messages.hpp"

#include <format>
#include <ranges>

namespace lunebar::services::compositor::hyprland {

namespace {

constexpr std::string_view kTarget = "compositor";
constexpr std::string_view kNoInstance = "HYPRLAND_INSTANCE_SIGNATURE isn't set";

std::string_view trimmed(std::string_view text) {
    constexpr std::string_view space = " \t\r\n";
    const auto first = text.find_first_not_of(space);
    return first == std::string_view::npos
               ? std::string_view()
               : text.substr(first, text.find_last_not_of(space) - first + 1);
}

// The connection and the answer so far, kept until the exchange ends.
core::Task<std::string> exchange(core::Scheduler& scheduler, core::SocketConnector& connector,
                                 const std::string& path, const std::string& request,
                                 std::stop_token stop) {
    const auto answer = std::make_shared<std::string>();
    co_await core::await_callback<void>(
        scheduler, std::move(stop),
        [&](const core::Completion<void>& done) -> std::move_only_function<void()> {
            auto connection = connector.connect(
                path, {.on_ready =
                           [done](std::optional<std::string> error) {
                               if (error) {
                                   done.set_error(core::Error::failed(*error));
                               }
                           },
                       .on_data = [answer](std::string_view chunk) { answer->append(chunk); },
                       .on_end =
                           [done](std::optional<std::string> error) {
                               if (error) {
                                   done.set_error(core::Error::failed(*error));
                               } else {
                                   done.set_done();
                               }
                           }});
            connection->write(request);
            return [connection = std::move(connection)] {};
        });
    co_return *answer;
}

} // namespace

Caps ipc_caps() {
    return Caps({Cap::Workspaces, Cap::Windows, Cap::WindowWorkspaces, Cap::MoveWindows,
                 Cap::Urgent, Cap::Fullscreen, Cap::KeyboardLayout, Cap::Modes,
                 Cap::PowerOffMonitors, Cap::Quit, Cap::PopupKeys, Cap::EntryKeys});
}

core::Task<std::string> ask(core::Scheduler& scheduler, core::SocketConnector& connector,
                            std::string path, std::string request, std::stop_token stop) {
    try {
        co_return co_await core::within(
            scheduler, kAnswerTimeout, std::move(stop), [&](std::stop_token inner) {
                return exchange(scheduler, connector, path, request, std::move(inner));
            });
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            throw;
        }
        throw core::Error::failed(
            error.kind() == core::ErrorKind::TimedOut
                ? std::format("{}: no answer within {} s", path, kAnswerTimeout.count() / 1000)
                : std::format("{}: {}", path, error.what()));
    }
}

core::Task<void> dispatch(core::Scheduler& scheduler, core::SocketConnector& connector,
                          std::string path, std::string request, std::stop_token stop) {
    const auto answer =
        co_await ask(scheduler, connector, std::move(path), std::move(request), std::move(stop));
    if (trimmed(answer) != "ok") {
        throw core::Error::failed(std::string(trimmed(answer)));
    }
}

Live::Live(core::Scheduler& scheduler, core::SocketConnector& connector, std::string requests,
           Items& items)
    : scheduler_(scheduler), connector_(connector), requests_(std::move(requests)), items_(items),
      refetcher_(scheduler,
                 {.backend = "hyprland",
                  .fetch = [this](std::stop_token stop) -> core::Task<Snapshot> {
                      std::vector<std::string> replies;
                      for (const auto query : kQueries) {
                          replies.push_back(co_await ask(scheduler_, connector_, requests_,
                                                         std::string(query), stop));
                      }
                      co_return Snapshot::parse(replies);
                  },
                  .set = [this](Snapshot snapshot) { state_.set(std::move(snapshot)); },
                  .publish = [this] { publish(); }}) {
}

core::Task<void> Live::listen(std::string path, std::stop_token stop) {
    co_await core::await_callback<void>(
        scheduler_, std::move(stop),
        [&](const core::Completion<void>& done) -> std::move_only_function<void()> {
            events_ = connector_.connect(
                path, {.on_ready =
                           [done, path](std::optional<std::string> error) {
                               if (error) {
                                   done.set_error(core::Error::failed(
                                       std::format("can't connect to {}: {}", path, *error)));
                               } else {
                                   done.set_done();
                               }
                           },
                       .on_data =
                           [this](std::string_view chunk) {
                               if (const auto lines = splitter_.push(chunk)) {
                                   apply(*lines);
                               }
                           },
                       .on_end =
                           [](std::optional<std::string> error) {
                               core::log_warn(kTarget, "hyprland event stream ended: {}",
                                              error.value_or("hyprland closed it"));
                           }});
            return [this] { events_.reset(); };
        });
}

void Live::apply(std::string_view lines) {
    bool changed = false;
    bool stale = false;
    for (const auto line : std::views::split(lines, '\n')) {
        if (const auto event = parse_event(std::string_view(line))) {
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
    lists.mode = state_.submap();
    items_.publish(std::move(lists));
}

Hyprland::Hyprland(core::Scheduler& scheduler, core::SocketConnector& connector,
                   std::optional<std::string> runtime, std::optional<std::string> signature)
    : scheduler_(scheduler), connector_(connector) {
    if (runtime && signature) {
        const auto dir = std::format("{}/hypr/{}", *runtime, *signature);
        sockets_ = Sockets{.requests = dir + "/.socket.sock", .events = dir + "/.socket2.sock"};
    }
}

core::Task<Caps> Hyprland::start(const Wayland& /*wayland*/, Items& items, std::stop_token stop) {
    co_await connect(items, std::move(stop));
    co_return ipc_caps();
}

core::Task<void> Hyprland::connect(Items& items, std::stop_token stop) {
    if (!sockets_) {
        throw core::Error::failed(std::string(kNoInstance));
    }
    const auto status = co_await ask(scheduler_, connector_, sockets_->requests, "j/status", stop);
    syntax_ = lua_config(status) ? Syntax::Lua : Syntax::Hyprlang;
    auto live = std::make_unique<Live>(scheduler_, connector_, sockets_->requests, items);
    // Events from here on aren't missed: the snapshot comes after the stream is open.
    co_await live->listen(sockets_->events, stop);
    co_await live->first_snapshot(stop);
    live_ = std::move(live);
}

std::expected<void, std::string> Hyprland::run(const Command& command) {
    if (!sockets_) {
        return std::unexpected(std::string(kNoInstance));
    }
    auto line = request(command, syntax_);
    if (!line) {
        return std::unexpected(std::move(line).error());
    }
    commands_.spawn(
        [](std::stop_token stop, Hyprland* self, std::string name,
           std::string request) -> core::Task<void> {
            try {
                co_await dispatch(self->scheduler_, self->connector_, self->sockets_->requests,
                                  std::move(request), std::move(stop));
            } catch (const core::Error& error) {
                if (error.kind() != core::ErrorKind::Cancelled) {
                    core::log_warn(kTarget, "{}: {}", name, error.what());
                }
            }
        },
        this, std::string(command.name()), *std::move(line));
    return {};
}

void Hyprland::stop() {
    live_.reset();
}

} // namespace lunebar::services::compositor::hyprland
