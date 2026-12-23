#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/fakes/fake_object.hpp"
#include "lunebar/fakes/private_bus.hpp"
#include "lunebar/platform/dbus/bus.hpp"

#include <map>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::app {

/// The private D-Bus session of a JS test (`dbus_service`): the test service on it and the objects
/// the test scripts. What cannot be done is a `contract::HostError`.
class FakeBus {
public:
    /// Starts the daemon and takes both of `buses`' names to it; what JS needs to find the service.
    /// Throws when there is no `dbus-daemon`, or one is running already.
    [[nodiscard]] contract::Value start(platform::dbus::Buses& buses);

    void own(bool owned);
    void count(std::uint32_t count);
    void server(std::string name);
    void object(const std::string& path, std::string_view xml);
    void reply(const std::string& path, const std::string& method, const std::string& text);
    void property(const std::string& path, const std::string& name, const std::string& text,
                  bool invalidate);
    [[nodiscard]] contract::Value calls(const std::string& path);

private:
    struct Running {
        fakes::PrivateBus bus;
        platform::dbus::Connection server;
        std::unique_ptr<fakes::FakeService> service;
        std::map<std::string, std::unique_ptr<fakes::FakeObject>> objects;
    };

    Running& running();
    fakes::FakeObject& object_at(const std::string& path);

    std::optional<Running> running_;
};

} // namespace lunebar::app
