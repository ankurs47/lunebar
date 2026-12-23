#pragma once

#include "lunebar/app/ipc/protocol.hpp"

#include <chrono>
#include <expected>
#include <filesystem>
#include <string>

namespace lunebar::app::ipc {

/// Why a request got no reply.
struct Failure {
    enum class Kind : unsigned char {
        /// Nothing listens on the socket.
        NoBar,
        /// Something does, and the talk went wrong.
        Broken,
    };

    Kind kind = Kind::Broken;
    std::string message;
};

/// How long a request and its reply may take.
inline constexpr std::chrono::seconds kExchangeLimit{20};

/// Sends `request` to the bar on `socket` and waits for its reply, for `limit` at most. It
/// blocks: the command line has nothing else to do, and the bar never calls it.
[[nodiscard]] std::expected<Reply, Failure> send(const std::filesystem::path& socket,
                                                 const Request& request,
                                                 std::chrono::milliseconds limit = kExchangeLimit);

/// Asks a bar to reload if one runs: whether one did, or the reason it could not.
[[nodiscard]] std::expected<bool, std::string>
reload_if_running(const std::filesystem::path& socket);

} // namespace lunebar::app::ipc
