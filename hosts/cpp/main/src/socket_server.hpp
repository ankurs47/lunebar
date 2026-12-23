#pragma once

#include "lunebar/contract/generated/host_bindings.hpp"
#include "lunebar/contract/resource.hpp"

#include <giomm/cancellable.h>
#include <giomm/socketconnection.h>
#include <giomm/socketservice.h>

#include <memory>
#include <string>

namespace lunebar::app {

/// What a JS test's `serve` makes: a Unix socket server, for the code under test to connect to.
/// Each line the current client sends arrives as a `line` event; `send` and `drop_client` act on
/// that client.
class SocketServer final : public contract::Resource {
public:
    /// Listens at `path`. Throws `Glib::Error` when it cannot.
    [[nodiscard]] static std::unique_ptr<SocketServer>
    listen(const std::string& path, contract::bindings::EventEmitter events);

    ~SocketServer() override;

    [[nodiscard]] std::string_view kind() const noexcept override { return "test"; }

    void send(const std::string& text);
    void drop_client();

private:
    struct Client;

    SocketServer() = default;
    void accept(const Glib::RefPtr<Gio::SocketConnection>& connection);

    Glib::RefPtr<Gio::SocketService> service_ = Gio::SocketService::create();
    Glib::RefPtr<Gio::Cancellable> stop_ = Gio::Cancellable::create();
    std::shared_ptr<contract::bindings::EventEmitter> events_;
    Glib::RefPtr<Gio::SocketConnection> client_;
};

} // namespace lunebar::app
