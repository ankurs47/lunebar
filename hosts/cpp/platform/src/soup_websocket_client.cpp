#include "lunebar/platform/soup_websocket_client.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/core/text.hpp"

#include "soup_message.hpp"

#include <giomm/cancellable.h>

#include <format>
#include <libsoup/soup.h>

namespace lunebar::platform {

namespace {

struct Unref {
    void operator()(SoupWebsocketConnection* connection) const noexcept {
        g_object_unref(connection);
    }
};

/// One connection's state. The signal handlers get it as a raw pointer, so they are disconnected
/// before it goes (`close`), and the pending connect holds it by `shared_ptr`.
struct Session : std::enable_shared_from_this<Session> {
    Glib::RefPtr<Gio::Cancellable> cancellable = Gio::Cancellable::create();
    std::unique_ptr<SoupWebsocketConnection, Unref> connection;
    core::WebSocketCallbacks callbacks;
    core::ScopedTimer timeout;
    std::vector<gulong> handlers;
    std::string last_error;
    /// The largest incoming message, in bytes; 0 keeps libsoup's own limit.
    std::uint32_t max_message_bytes = 0;
    bool timed_out = false;
    bool closed = false;
    bool ended = false;

    void close() {
        closed = true;
        timeout = {};
        cancellable->cancel();
        if (!connection) {
            return;
        }
        for (const auto handler : handlers) {
            g_signal_handler_disconnect(connection.get(), handler);
        }
        handlers.clear();
        if (soup_websocket_connection_get_state(connection.get()) == SOUP_WEBSOCKET_STATE_OPEN) {
            soup_websocket_connection_close(connection.get(), 1000, nullptr);
        }
    }

    void send(std::string_view text) {
        if (!connection ||
            soup_websocket_connection_get_state(connection.get()) != SOUP_WEBSOCKET_STATE_OPEN) {
            throw core::Error::failed("the connection is closed");
        }
        // By length: `send_text` stops at a NUL, which a message may hold.
        const std::unique_ptr<GBytes, decltype(&g_bytes_unref)> bytes(
            g_bytes_new(text.data(), text.size()), g_bytes_unref);
        soup_websocket_connection_send_message(connection.get(), SOUP_WEBSOCKET_DATA_TEXT,
                                               bytes.get());
    }

    void opened(GObject* source, GAsyncResult* result) {
        timeout = {};
        GError* error = nullptr;
        std::unique_ptr<SoupWebsocketConnection, Unref> made(
            soup_session_websocket_connect_finish(SOUP_SESSION(source), result, &error));
        const std::string why = error != nullptr ? error->message : "";
        g_clear_error(&error);
        if (closed) {
            return;
        }
        if (!made) {
            callbacks.on_ready(timed_out ? "timed out connecting" : why);
            return;
        }
        connection = std::move(made);
        if (max_message_bytes > 0) {
            soup_websocket_connection_set_max_incoming_payload_size(connection.get(),
                                                                    max_message_bytes);
        }
        soup_websocket_connection_set_keepalive_interval(connection.get(),
                                                         SoupWebSocketClient::kKeepaliveSeconds);
        soup_websocket_connection_set_keepalive_pong_timeout(
            connection.get(), SoupWebSocketClient::kPongTimeoutSeconds);
        watch();
        callbacks.on_ready(std::nullopt);
    }

    void watch() {
        auto* object = connection.get();
        handlers.push_back(
            g_signal_connect(object, "message", G_CALLBACK(&Session::on_message), this));
        handlers.push_back(g_signal_connect(object, "error", G_CALLBACK(&Session::on_error), this));
        handlers.push_back(
            g_signal_connect(object, "closed", G_CALLBACK(&Session::on_closed), this));
    }

    static void on_message(SoupWebsocketConnection* /*unused*/, gint type, GBytes* bytes,
                           gpointer self) {
        auto& session = *static_cast<Session*>(self);
        // A handler can free the connection (`ws.close()`, an owner disposed) from inside this
        // call; the session, and the callbacks running, stay until it returns.
        const auto keep = session.shared_from_this();
        gsize size = 0;
        const auto* data = static_cast<const char*>(g_bytes_get_data(bytes, &size));
        if (type != SOUP_WEBSOCKET_DATA_TEXT) {
            core::log_debug("websocket", "dropped a binary message of {} bytes", size);
            return;
        }
        session.callbacks.on_message(core::to_valid_utf8(std::string_view(data, size)));
    }

    static void on_error(SoupWebsocketConnection* /*unused*/, GError* error, gpointer self) {
        static_cast<Session*>(self)->last_error = error->message;
    }

    // The last error seen, or the close code and reason.
    static void on_closed(SoupWebsocketConnection* connection, gpointer self) {
        auto& session = *static_cast<Session*>(self);
        if (session.ended) {
            return;
        }
        const auto keep = session.shared_from_this(); // as in `on_message`
        session.ended = true;
        std::optional<std::string> reason;
        if (!session.last_error.empty()) {
            reason = session.last_error;
        } else if (const auto code = soup_websocket_connection_get_close_code(connection);
                   code != 1000 && code != 1001) {
            const char* data = soup_websocket_connection_get_close_data(connection);
            reason = std::format("closed with {} {}", code, data != nullptr ? data : "");
            reason->erase(reason->find_last_not_of(' ') + 1);
        }
        session.callbacks.on_end(std::move(reason));
    }
};

void connected(GObject* source, GAsyncResult* result, gpointer data) {
    const std::unique_ptr<std::shared_ptr<Session>> session(
        static_cast<std::shared_ptr<Session>*>(data));
    (*session)->opened(source, result);
}

class Connection final : public core::WebSocketConnection {
public:
    explicit Connection(std::shared_ptr<Session> session) noexcept : session_(std::move(session)) {}
    ~Connection() override { session_->close(); }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    void send(std::string_view text) override { session_->send(text); }

private:
    std::shared_ptr<Session> session_;
};

} // namespace

std::unique_ptr<core::WebSocketConnection>
SoupWebSocketClient::connect(core::WebSocketRequest request, core::WebSocketCallbacks callbacks) {
    const auto message = make_soup_message({.method = "GET",
                                            .url = request.url,
                                            .headers = request.headers,
                                            .body = {},
                                            .timeout = {}});
    auto session = std::make_shared<Session>();
    session->callbacks = std::move(callbacks);
    session->max_message_bytes = request.max_message_bytes;
    session->timeout = core::ScopedTimer(
        scheduler_, scheduler_.after(kConnectTimeout, [weak = std::weak_ptr(session)] {
            if (const auto pending = weak.lock()) {
                pending->timed_out = true;
                pending->cancellable->cancel();
            }
        }));
    std::vector<char*> protocols; // libsoup takes them mutable, though it only reads them
    for (auto& protocol : request.protocols) {
        protocols.push_back(protocol.data());
    }
    protocols.push_back(nullptr);
    soup_session_websocket_connect_async(http_.session(), message.get(), nullptr, protocols.data(),
                                         G_PRIORITY_DEFAULT, session->cancellable->gobj(),
                                         &connected, new std::shared_ptr<Session>(session));
    return std::make_unique<Connection>(std::move(session));
}

} // namespace lunebar::platform
