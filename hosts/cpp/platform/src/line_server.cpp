#include "lunebar/platform/line_server.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/platform/gio_call.hpp"

#include <giomm/socketconnection.h>
#include <giomm/socketservice.h>
#include <giomm/unixsocketaddress.h>
#include <glibmm/bytes.h>

#include <algorithm>
#include <format>

namespace lunebar::platform {

namespace {

using Connection = Glib::RefPtr<Gio::SocketConnection>;

constexpr gsize kChunk = 4096;

double seconds(std::chrono::milliseconds span) {
    return static_cast<double>(span.count()) / 1000.0;
}

// The request's first line: the bytes up to a newline, or to the end of the stream.
core::Task<std::string> read_line(core::Scheduler& scheduler, Connection connection,
                                  std::stop_token stop) {
    const auto input = connection->get_input_stream();
    std::string bytes;
    while (!bytes.contains('\n')) {
        const auto chunk = co_await gio_call(
            scheduler, LineServer::kRequestLimit, stop,
            [input](const Gio::SlotAsyncReady& slot, const Glib::RefPtr<Gio::Cancellable>& cancel) {
                input->read_bytes_async(kChunk, slot, cancel);
            },
            [input](const Glib::RefPtr<Gio::AsyncResult>& result) {
                return input->read_bytes_finish(result);
            });
        gsize size = 0;
        const auto* const data = static_cast<const char*>(chunk->get_data(size));
        if (size == 0) {
            break;
        }
        bytes.append(data, size);
        if (bytes.size() > LineServer::kMaxRequest) {
            throw core::Error::invalid_argument(
                std::format("the request is over {} bytes", LineServer::kMaxRequest));
        }
    }
    if (const auto end = bytes.find('\n'); end != std::string::npos) {
        bytes.resize(end);
    }
    if (bytes.empty()) {
        throw core::Error::invalid_argument("empty request");
    }
    co_return bytes;
}

core::Task<void> write_all(core::Scheduler& scheduler, Connection connection, std::string reply,
                           std::stop_token stop) {
    const auto output = connection->get_output_stream();
    const auto text = std::make_shared<std::string>(std::move(reply));
    co_await gio_call(
        scheduler, LineServer::kReplyLimit, std::move(stop),
        [output, text](const Gio::SlotAsyncReady& slot,
                       const Glib::RefPtr<Gio::Cancellable>& cancel) {
            output->write_all_async(text->data(), text->size(), slot, cancel);
        },
        [output](const Glib::RefPtr<Gio::AsyncResult>& result) {
            gsize written = 0;
            output->write_all_finish(result, written);
        });
}

core::Task<void> close(core::Scheduler& scheduler, Connection connection, std::stop_token stop) {
    co_await gio_call(
        scheduler, LineServer::kReplyLimit, std::move(stop),
        [connection](const Gio::SlotAsyncReady& slot,
                     const Glib::RefPtr<Gio::Cancellable>& cancel) {
            connection->close_async(slot, cancel);
        },
        [connection](const Glib::RefPtr<Gio::AsyncResult>& result) {
            connection->close_finish(result);
        });
}

class Server final : public LineServer {
public:
    Server(core::Scheduler& scheduler, std::filesystem::path path, LineHandler handler)
        : scheduler_(scheduler), path_(std::move(path)), handler_(std::move(handler)),
          service_(Gio::SocketService::create()) {}

    ~Server() override {
        service_->stop();
        service_->close();
        connections_.request_stop();
        std::error_code ignored;
        std::filesystem::remove(path_, ignored);
    }

    [[nodiscard]] std::expected<void, std::string> listen() {
        std::error_code ignored;
        std::filesystem::remove(path_, ignored);
        try {
            Glib::RefPtr<Gio::SocketAddress> effective;
            service_->add_address(Gio::UnixSocketAddress::create(path_.string()),
                                  Gio::Socket::Type::STREAM, Gio::Socket::Protocol::DEFAULT,
                                  effective);
        } catch (const Glib::Error& error) {
            return std::unexpected(std::format("{}: {}", path_.string(), error.what()));
        }
        std::error_code failed;
        std::filesystem::permissions(
            path_, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
            std::filesystem::perm_options::replace, failed);
        if (failed) {
            return std::unexpected(std::format("{}: {}", path_.string(), failed.message()));
        }
        service_->signal_incoming().connect(
            [this](const Connection& connection, const Glib::RefPtr<Glib::Object>&) {
                accept(connection);
                return true;
            },
            false);
        service_->start();
        return {};
    }

private:
    void accept(const Connection& connection) {
        connections_.spawn(
            [](std::stop_token stop, Server* self, Connection connection) -> core::Task<void> {
                co_await self->serve(connection, stop);
                self->handler_.replied();
            },
            this, connection);
    }

    // The request line, or the reply that refuses it.
    core::Task<std::expected<std::string, std::string>> request_of(Connection connection,
                                                                   std::stop_token stop) {
        try {
            co_return co_await core::within(
                scheduler_, kRequestLimit, stop, [this, connection](std::stop_token child) {
                    return read_line(scheduler_, connection, std::move(child));
                });
        } catch (const core::Error& error) {
            if (error.kind() == core::ErrorKind::Cancelled) {
                throw;
            }
            co_return std::unexpected(
                handler_.refuse(error.kind() == core::ErrorKind::TimedOut
                                    ? std::format("no request within {} s", seconds(kRequestLimit))
                                    : std::string(error.what())));
        }
    }

    // The reply to the request: the handler's, or the refusal of what it failed with.
    core::Task<std::string> reply_to(Connection connection, std::stop_token stop) {
        const auto line = co_await request_of(connection, stop);
        if (!line) {
            co_return line.error();
        }
        try {
            co_return co_await core::within(scheduler_, handler_.answer_limit, stop,
                                            [this, line = *line](std::stop_token child) {
                                                return handler_.answer(line, std::move(child));
                                            });
        } catch (const core::Error& error) {
            if (error.kind() == core::ErrorKind::Cancelled) {
                throw;
            }
            co_return handler_.refuse(
                error.kind() == core::ErrorKind::TimedOut
                    ? std::format("no answer within {} s", seconds(handler_.answer_limit))
                    : std::string(error.what()));
        }
    }

    core::Task<void> serve(Connection connection, std::stop_token stop) {
        try {
            auto reply = co_await reply_to(connection, stop);
            co_await write_all(scheduler_, connection, std::move(reply), stop);
            co_await close(scheduler_, connection, stop);
        } catch (const core::Error& error) {
            // Gone, or never listening: nothing to tell, and the connection closes with its refs.
            core::log_debug("ipc", "a connection ended early: {}", error.what());
        }
    }

    core::Scheduler& scheduler_;
    std::filesystem::path path_;
    LineHandler handler_;
    Glib::RefPtr<Gio::SocketService> service_;
    core::TaskScope connections_;
};

} // namespace

std::expected<std::unique_ptr<LineServer>, std::string>
LineServer::bind(core::Scheduler& scheduler, const std::filesystem::path& path,
                 LineHandler handler) {
    auto server = std::make_unique<Server>(scheduler, path, std::move(handler));
    if (auto listening = server->listen(); !listening) {
        return std::unexpected(std::move(listening).error());
    }
    return server;
}

} // namespace lunebar::platform
