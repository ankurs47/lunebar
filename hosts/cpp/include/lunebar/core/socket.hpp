#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::core {

/// What a Unix socket client reports. `on_ready` comes once, first: the connection is made, or
/// the message of why it could not be (and then nothing else comes). After a made connection,
/// `on_data` gets raw chunks as they arrive and `on_end` comes once, last: the peer closed
/// (no error) or a read failed. None is called once the connection is destroyed.
struct SocketCallbacks {
    std::move_only_function<void(std::optional<std::string> error)> on_ready;
    std::move_only_function<void(std::string_view)> on_data;
    std::move_only_function<void(std::optional<std::string> error)> on_end;
};

/// A client connection to a Unix socket. Destroying it closes the socket.
class SocketConnection {
public:
    virtual ~SocketConnection() = default;

    /// Queues `text` to send, in order. Text written before the connection is made waits for it;
    /// text that cannot be sent (the peer has gone, or the connection failed) is dropped.
    virtual void write(std::string_view text) = 0;
};

/// Connects to Unix sockets (implemented on GIO, and by test fakes).
class SocketConnector {
public:
    virtual ~SocketConnector() = default;

    /// Starts connecting to the socket at `path`; gives up after a timeout.
    [[nodiscard]] virtual std::unique_ptr<SocketConnection> connect(std::string path,
                                                                    SocketCallbacks callbacks) = 0;
};

} // namespace lunebar::core
