#pragma once

// Sway's i3 IPC transport: each message is `i3-ipc`, the payload's length and the message type
// (both u32 in the host's byte order), then the JSON payload. Events set the type's high bit.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/socket.hpp"
#include "lunebar/core/task.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::compositor::sway {

inline constexpr std::uint32_t kRunCommand = 0;
inline constexpr std::uint32_t kGetWorkspaces = 1;
inline constexpr std::uint32_t kSubscribe = 2;
inline constexpr std::uint32_t kGetTree = 4;
inline constexpr std::uint32_t kGetBindingState = 12;
inline constexpr std::uint32_t kGetInputs = 100;
/// Set on the type of every event.
inline constexpr std::uint32_t kEvent = 1U << 31U;
inline constexpr std::uint32_t kModeEvent = kEvent | 2U;
inline constexpr std::uint32_t kWindowEvent = kEvent | 3U;

/// How long one exchange may take.
inline constexpr std::chrono::milliseconds kAnswerTimeout{2000};

struct Message {
    std::uint32_t kind = 0;
    std::string payload;

    [[nodiscard]] bool operator==(const Message&) const = default;
};

/// One request of an exchange.
struct Request {
    std::uint32_t kind = 0;
    std::string payload;
};

/// The bytes of one message.
[[nodiscard]] std::string frame(std::uint32_t kind, std::string_view payload);

/// Splits the messages out of the bytes read so far, keeping a partial one for the next read.
class Frames {
public:
    /// The messages `chunk` completes, or why the bytes aren't Sway's.
    [[nodiscard]] std::expected<std::vector<Message>, std::string> push(std::string_view chunk);

private:
    std::string bytes_;
};

/// Sends each request in turn on one connection of its own, as Sway's tools do, and returns the
/// replies in order. Sway's socket has a small listen backlog, so connections at once can be
/// refused while it's busy. Throws `core::Error` naming `path`.
[[nodiscard]] core::Task<std::vector<std::string>>
ask(core::Scheduler& scheduler, core::SocketConnector& connector, std::string path,
    std::vector<Request> requests, std::stop_token stop);

} // namespace lunebar::services::compositor::sway
