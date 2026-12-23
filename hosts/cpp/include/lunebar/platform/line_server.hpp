#pragma once

// A Unix socket that answers each connection's one request line with one reply line, and closes.
// It is how `lunebar msg` reaches the bar. The server knows lines, not what they say.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <chrono>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>

namespace lunebar::platform {

/// What the server asks of whoever answers.
struct LineHandler {
    /// How long `answer` has.
    std::chrono::milliseconds answer_limit{10'000};
    /// The reply line for a request line (without its newline); `stop` is requested when the
    /// answer is given up on.
    std::function<core::Task<std::string>(std::string line, std::stop_token stop)> answer;
    /// The reply line for a request that is no line: too long, empty, or late.
    std::function<std::string(std::string reason)> refuse;
    /// Called once a connection is done, whether its reply was written or not.
    std::function<void()> replied;
};

class LineServer {
public:
    /// The longest request line.
    static constexpr std::size_t kMaxRequest = std::size_t{64} * 1024;
    /// How long a client has to send its line, and to take its reply.
    static constexpr std::chrono::milliseconds kRequestLimit{1000};
    static constexpr std::chrono::milliseconds kReplyLimit{5000};

    /// Listens on `path` (replacing a stale socket), for its owner alone. The reason it could not.
    [[nodiscard]] static std::expected<std::unique_ptr<LineServer>, std::string>
    bind(core::Scheduler& scheduler, const std::filesystem::path& path, LineHandler handler);

    /// Stops listening, drops the connections being served, and removes the socket.
    virtual ~LineServer() = default;

    LineServer(const LineServer&) = delete;
    LineServer& operator=(const LineServer&) = delete;

protected:
    LineServer() = default;
};

} // namespace lunebar::platform
