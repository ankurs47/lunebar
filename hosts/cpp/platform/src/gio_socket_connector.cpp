#include "lunebar/platform/gio_socket_connector.hpp"

#include "lunebar/core/log.hpp"

#include "read_loop.hpp"

#include <giomm/socketclient.h>
#include <giomm/socketconnection.h>
#include <giomm/unixsocketaddress.h>

namespace lunebar::platform {

namespace {

/// One connection's state, shared with the GIO callbacks it has pending.
struct Session : std::enable_shared_from_this<Session> {
    Glib::RefPtr<Gio::Cancellable> cancellable = Gio::Cancellable::create();
    Glib::RefPtr<Gio::SocketConnection> connection;
    core::SocketCallbacks callbacks;
    core::ScopedTimer timeout;
    bool timed_out = false;
    bool closed = false;

    void close() {
        closed = true;
        timeout = {};
        cancellable->cancel();
        if (connection) {
            try {
                connection->close();
            } catch (const Glib::Error& error) {
                core::log_debug("socket", "close: {}", error.what());
            }
        }
    }

    void connected(const Glib::RefPtr<Gio::SocketClient>& client,
                   Glib::RefPtr<Gio::AsyncResult>& result) {
        timeout = {};
        if (closed) {
            return;
        }
        try {
            connection = client->connect_finish(result);
        } catch (const Glib::Error& error) {
            const std::string why = timed_out ? "connecting timed out" : error.what();
            callbacks.on_ready(why);
            return;
        }
        callbacks.on_ready(std::nullopt);
        if (!closed) {
            read();
        }
    }

    void read() {
        ReadLoop::start(
            connection->get_input_stream(), cancellable,
            [self = shared_from_this()](std::string_view chunk) { self->callbacks.on_data(chunk); },
            [self = shared_from_this()](std::optional<std::string> error) {
                self->callbacks.on_end(std::move(error));
            });
    }
};

class Connection final : public core::SocketConnection {
public:
    explicit Connection(std::shared_ptr<Session> session) noexcept : session_(std::move(session)) {}
    ~Connection() override { session_->close(); }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

private:
    std::shared_ptr<Session> session_;
};

} // namespace

std::unique_ptr<core::SocketConnection>
GioSocketConnector::connect(std::string path, core::SocketCallbacks callbacks) {
    auto session = std::make_shared<Session>();
    session->callbacks = std::move(callbacks);
    session->timeout = core::ScopedTimer(
        scheduler_, scheduler_.after(kConnectTimeout, [weak = std::weak_ptr(session)] {
            if (const auto pending = weak.lock()) {
                pending->timed_out = true;
                pending->cancellable->cancel();
            }
        }));
    const auto client = Gio::SocketClient::create();
    client->connect_async(Gio::UnixSocketAddress::create(path), session->cancellable,
                          [session, client](Glib::RefPtr<Gio::AsyncResult>& result) {
                              session->connected(client, result);
                          });
    return std::make_unique<Connection>(std::move(session));
}

} // namespace lunebar::platform
