#include "socket_server.hpp"

#include "lunebar/core/lines.hpp"
#include "lunebar/core/log.hpp"

#include <giomm/unixsocketaddress.h>
#include <glibmm/bytes.h>

#include <sstream>

namespace lunebar::app {

namespace {

constexpr gsize kChunk = gsize{64} * 1024;

/// The lines of `batch`, one `line` event each.
void emit_lines(contract::bindings::EventEmitter& events, const std::string& batch) {
    std::istringstream lines(batch);
    for (std::string line; std::getline(lines, line);) {
        events.emit("line", contract::Value(std::move(line)));
    }
}

/// Reads one client's input to its end, as lines.
class Reader : public std::enable_shared_from_this<Reader> {
public:
    Reader(Glib::RefPtr<Gio::InputStream> input, Glib::RefPtr<Gio::Cancellable> stop,
           std::shared_ptr<contract::bindings::EventEmitter> events)
        : input_(std::move(input)), stop_(std::move(stop)), events_(std::move(events)) {}

    void next() {
        input_->read_bytes_async(
            kChunk,
            [self = shared_from_this()](const Glib::RefPtr<Gio::AsyncResult>& result) {
                self->received(result);
            },
            stop_);
    }

private:
    void received(const Glib::RefPtr<Gio::AsyncResult>& result) {
        Glib::RefPtr<Glib::Bytes> bytes;
        try {
            bytes = input_->read_bytes_finish(result);
        } catch (const Glib::Error& error) {
            core::log_debug("test", "a client's input ended: {}", error.what());
        }
        if (!bytes || bytes->get_size() == 0) {
            if (const auto last = lines_.finish()) {
                emit_lines(*events_, *last);
            }
            return;
        }
        const auto* const data = static_cast<const char*>(bytes->get_data(bytes_size_));
        if (const auto batch = lines_.push(std::string_view(data, bytes->get_size()))) {
            emit_lines(*events_, *batch);
        }
        next();
    }

    Glib::RefPtr<Gio::InputStream> input_;
    Glib::RefPtr<Gio::Cancellable> stop_;
    std::shared_ptr<contract::bindings::EventEmitter> events_;
    core::LineSplitter lines_;
    gsize bytes_size_ = 0;
};

} // namespace

std::unique_ptr<SocketServer> SocketServer::listen(const std::string& path,
                                                   contract::bindings::EventEmitter events) {
    std::unique_ptr<SocketServer> server(new SocketServer());
    server->events_ = std::make_shared<contract::bindings::EventEmitter>(std::move(events));
    Glib::RefPtr<Gio::SocketAddress> bound;
    server->service_->add_address(Gio::UnixSocketAddress::create(path), Gio::Socket::Type::STREAM,
                                  Gio::Socket::Protocol::DEFAULT, bound);
    auto* const raw = server.get();
    server->service_->signal_incoming().connect(
        [raw](const Glib::RefPtr<Gio::SocketConnection>& connection,
              const Glib::RefPtr<Glib::Object>&) {
            raw->accept(connection);
            // Handled: GIO does not offer it to other handlers.
            return true;
        },
        false);
    server->service_->start();
    return server;
}

void SocketServer::accept(const Glib::RefPtr<Gio::SocketConnection>& connection) {
    client_ = connection;
    std::make_shared<Reader>(connection->get_input_stream(), stop_, events_)->next();
}

void SocketServer::send(const std::string& text) {
    if (client_) {
        gsize written = 0;
        client_->get_output_stream()->write_all(text, written);
    }
}

void SocketServer::drop_client() {
    if (client_) {
        client_->close();
        client_.reset();
    }
}

SocketServer::~SocketServer() {
    stop_->cancel();
    drop_client();
    service_->stop();
    service_->close();
}

} // namespace lunebar::app
