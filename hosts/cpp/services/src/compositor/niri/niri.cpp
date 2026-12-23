#include "lunebar/services/compositor/niri/niri.hpp"

#include "lunebar/core/async_op.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/services/compositor/niri/events.hpp"
#include "lunebar/services/compositor/niri/requests.hpp"

#include <format>
#include <ranges>

namespace lunebar::services::compositor::niri {

namespace {

constexpr std::string_view kTarget = "compositor";
constexpr std::string_view kNoSocket = "NIRI_SOCKET isn't set";

// Niri's answer is the first line: `{"Ok": ...}` or `{"Err": "..."}`.
std::expected<void, std::string> answer_in(std::string_view lines) {
    return parse_line(lines.substr(0, lines.find('\n'))).transform([](const auto&) {});
}

core::Task<void> exchange(core::Scheduler& scheduler, core::SocketConnector& connector,
                          const std::string& path, const std::string& line, std::stop_token stop) {
    // The splitter is shared with the callbacks, which the connection owns.
    const auto splitter = std::make_shared<core::LineSplitter>();
    co_await core::await_callback<void>(
        scheduler, std::move(stop),
        [&](const core::Completion<void>& done) -> std::move_only_function<void()> {
            auto connection = connector.connect(
                path, {.on_ready =
                           [done, path](std::optional<std::string> error) {
                               if (error) {
                                   done.set_error(core::Error::failed(
                                       std::format("can't connect to {}: {}", path, *error)));
                               }
                           },
                       .on_data =
                           [done, splitter](std::string_view chunk) {
                               const auto lines = splitter->push(chunk);
                               if (!lines) {
                                   return;
                               }
                               if (const auto answer = answer_in(*lines)) {
                                   done.set_done();
                               } else {
                                   done.set_error(core::Error::failed(answer.error()));
                               }
                           },
                       .on_end =
                           [done](const std::optional<std::string>& /*error*/) {
                               done.set_error(
                                   core::Error::failed("niri closed the connection unanswered"));
                           }});
            connection->write(line);
            // Open until the answer comes.
            return [connection = std::move(connection)] {};
        });
}

} // namespace

Caps ipc_caps() {
    return Caps({Cap::EntryKeys, Cap::Workspaces, Cap::Windows, Cap::WindowWorkspaces,
                 Cap::MoveWindows, Cap::Urgent, Cap::Columns, Cap::KeyboardLayout, Cap::Overview,
                 Cap::PowerOffMonitors, Cap::Quit});
}

core::Task<void> send(core::Scheduler& scheduler, core::SocketConnector& connector,
                      std::string path, std::string line, std::stop_token stop) {
    try {
        co_await core::within(
            scheduler, kAnswerTimeout, std::move(stop), [&](std::stop_token inner) {
                return exchange(scheduler, connector, path, line, std::move(inner));
            });
    } catch (const core::Error& error) {
        if (error.kind() != core::ErrorKind::TimedOut) {
            throw;
        }
        throw core::Error::failed(
            std::format("no answer within {} s", kAnswerTimeout.count() / 1000));
    }
}

Niri::Niri(core::Scheduler& scheduler, core::SocketConnector& connector,
           std::optional<std::string> socket)
    : scheduler_(scheduler), connector_(connector), socket_(std::move(socket)) {
}

core::Task<Caps> Niri::start(Wayland /*wayland*/, Items& items, std::stop_token stop) {
    if (!socket_) {
        throw core::Error::failed(std::string(kNoSocket));
    }
    items_ = &items;
    const auto path = *socket_;
    co_await core::await_callback<void>(
        scheduler_, std::move(stop),
        [&](const core::Completion<void>& done) -> std::move_only_function<void()> {
            first_snapshot_ = done;
            events_ = connector_.connect(
                path, {.on_ready =
                           [done, path](std::optional<std::string> error) {
                               if (error) {
                                   done.set_error(core::Error::failed(
                                       std::format("can't connect to {}: {}", path, *error)));
                               }
                           },
                       .on_data =
                           [this](std::string_view chunk) {
                               if (const auto lines = splitter_.push(chunk)) {
                                   read_events(*lines);
                               }
                           },
                       .on_end =
                           [done](const std::optional<std::string>& error) {
                               const auto reason = error.value_or("niri closed it");
                               core::log_warn(kTarget, "niri event stream ended: {}", reason);
                               done.set_error(core::Error::failed(
                                   "the event stream ended before its first snapshot"));
                           }});
            events_->write("\"EventStream\"\n");
            return [this] {
                first_snapshot_.reset();
                events_.reset();
            };
        });
    first_snapshot_.reset();
    co_return ipc_caps();
}

void Niri::read_events(std::string_view lines) {
    bool changed = false;
    for (const auto line : std::views::split(lines, '\n')) {
        const auto parsed = parse_line(std::string_view(line));
        if (!parsed) {
            core::log_warn(kTarget, "niri: {}", parsed.error());
        } else if (*parsed) {
            state_.apply(**parsed);
            changed = true;
        }
    }
    if (!changed || !state_.ready()) {
        return;
    }
    items_->publish(state_.lists());
    if (first_snapshot_) {
        std::exchange(first_snapshot_, std::nullopt)->set_done();
    }
}

std::expected<void, std::string> Niri::run(const Command& command) {
    if (!socket_) {
        return std::unexpected(std::string(kNoSocket));
    }
    auto line = request(command);
    if (!line) {
        return std::unexpected(std::move(line).error());
    }
    commands_.spawn(
        [](std::stop_token stop, Niri* self, std::string name,
           std::string request_line) -> core::Task<void> {
            try {
                co_await send(self->scheduler_, self->connector_, *self->socket_,
                              std::move(request_line), std::move(stop));
            } catch (const core::Error& error) {
                if (error.kind() != core::ErrorKind::Cancelled) {
                    core::log_warn(kTarget, "{}: {}", name, error.what());
                }
            }
        },
        this, std::string(command.name()), *std::move(line));
    return {};
}

void Niri::stop() {
    events_.reset();
}

} // namespace lunebar::services::compositor::niri
