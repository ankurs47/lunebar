#include "lunebar/services/compositor/sway/ipc.hpp"

#include "lunebar/core/async_op.hpp"
#include "lunebar/core/error.hpp"

#include <algorithm>
#include <cstring>
#include <format>
#include <limits>
#include <memory>

namespace lunebar::services::compositor::sway {

namespace {

constexpr std::string_view kMagic = "i3-ipc";
constexpr std::size_t kHeader = kMagic.size() + (2 * sizeof(std::uint32_t));

std::uint32_t word_at(std::string_view bytes, std::size_t at) {
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + at, sizeof value);
    return value;
}

// What the exchange has so far, shared with the connection's callbacks.
struct Exchange {
    std::vector<Request> requests;
    std::vector<std::string> replies;
    Frames frames;
    core::SocketConnection* connection = nullptr;

    // Takes the replies in `chunk`; true once there is one for every request.
    std::expected<bool, std::string> take(std::string_view chunk) {
        auto messages = frames.push(chunk);
        if (!messages) {
            return std::unexpected(std::move(messages).error());
        }
        for (auto& message : *messages) {
            replies.push_back(std::move(message.payload));
            if (replies.size() < requests.size()) {
                const auto& next = requests[replies.size()];
                connection->write(frame(next.kind, next.payload));
            }
        }
        return replies.size() >= requests.size();
    }
};

core::Task<std::vector<std::string>> exchange(core::Scheduler& scheduler,
                                              core::SocketConnector& connector,
                                              const std::string& path,
                                              std::vector<Request> requests, std::stop_token stop) {
    const auto state = std::make_shared<Exchange>();
    state->requests = std::move(requests);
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
                       .on_data =
                           [done, state](std::string_view chunk) {
                               const auto finished = state->take(chunk);
                               if (!finished) {
                                   done.set_error(core::Error::failed(finished.error()));
                               } else if (*finished) {
                                   done.set_done();
                               }
                           },
                       .on_end =
                           [done](const std::optional<std::string>& error) {
                               done.set_error(core::Error::failed(
                                   error.value_or("sway closed the connection")));
                           }});
            state->connection = connection.get();
            const auto& first = state->requests.front();
            connection->write(frame(first.kind, first.payload));
            return [connection = std::move(connection)] {};
        });
    co_return std::move(state->replies);
}

} // namespace

std::string frame(std::uint32_t kind, std::string_view payload) {
    const auto length = static_cast<std::uint32_t>(
        std::min<std::size_t>(payload.size(), std::numeric_limits<std::uint32_t>::max()));
    std::string bytes(kMagic);
    bytes.append(reinterpret_cast<const char*>(&length), sizeof length);
    bytes.append(reinterpret_cast<const char*>(&kind), sizeof kind);
    bytes.append(payload);
    return bytes;
}

std::expected<std::vector<Message>, std::string> Frames::push(std::string_view chunk) {
    bytes_.append(chunk);
    std::vector<Message> messages;
    while (bytes_.size() >= kHeader) {
        if (!bytes_.starts_with(kMagic)) {
            return std::unexpected("bad message: no i3-ipc header");
        }
        const auto length = word_at(bytes_, kMagic.size());
        if (bytes_.size() - kHeader < length) {
            break;
        }
        messages.push_back({.kind = word_at(bytes_, kMagic.size() + sizeof(std::uint32_t)),
                            .payload = bytes_.substr(kHeader, length)});
        bytes_.erase(0, kHeader + length);
    }
    return messages;
}

core::Task<std::vector<std::string>> ask(core::Scheduler& scheduler,
                                         core::SocketConnector& connector, std::string path,
                                         std::vector<Request> requests, std::stop_token stop) {
    try {
        co_return co_await core::within(
            scheduler, kAnswerTimeout, std::move(stop), [&](std::stop_token inner) {
                return exchange(scheduler, connector, path, std::move(requests), std::move(inner));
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

} // namespace lunebar::services::compositor::sway
