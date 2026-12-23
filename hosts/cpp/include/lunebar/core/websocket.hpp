#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::core {

/// What a WebSocket is opened with.
struct WebSocketRequest {
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::vector<std::string> protocols;
    /// The largest message accepted, in bytes; a bigger one closes the connection.
    std::uint32_t max_message_bytes = 0;
};

/// What a connection reports. `on_ready` comes once, first: connected, or the message of why not
/// (and then nothing else comes). After that, `on_message` gets each text message (a binary frame
/// has no faithful text form and is dropped) and `on_end` comes once, last: the reason it closed,
/// nothing for a normal close. None is called once the connection is destroyed.
struct WebSocketCallbacks {
    std::move_only_function<void(std::optional<std::string> error)> on_ready;
    std::move_only_function<void(std::string text)> on_message;
    std::move_only_function<void(std::optional<std::string> reason)> on_end;
};

/// An open connection. Destroying it closes it (`1000`, normal) and stops its callbacks.
class WebSocketConnection {
public:
    virtual ~WebSocketConnection() = default;

    /// Sends a text message. Throws `Error::failed` once the connection is closed.
    virtual void send(std::string_view text) = 0;
};

/// Opens WebSockets (libsoup in the bar, a fake in tests).
class WebSocketClient {
public:
    virtual ~WebSocketClient() = default;

    /// Starts connecting; gives up after a timeout ("timed out connecting"). Throws
    /// `Error::invalid_argument` or `Error::failed` for a bad URL, header or protocol.
    [[nodiscard]] virtual std::unique_ptr<WebSocketConnection>
    connect(WebSocketRequest request, WebSocketCallbacks callbacks) = 0;
};

} // namespace lunebar::core
