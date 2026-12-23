#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"

namespace lunebar::bridge {

/// The `dbus` host functions (`docs/design/host.md`): a proxy, a name watch and an object manager
/// as handles that report on their callback, and the calls and writes that go to a proxy. Values
/// cross as JSON text.
class DbusHandlers final : public contract::bindings::dbus::Handlers {
public:
    explicit DbusHandlers(Bridge& bridge) noexcept : bridge_(bridge) {}

    core::Task<contract::Value> dbus_call(std::uint32_t proxy, std::string method, std::string args,
                                          std::stop_token stop) override;
    core::Task<contract::Value> dbus_set(std::uint32_t proxy, std::string property,
                                         std::string value, std::stop_token stop) override;
    std::unique_ptr<contract::Resource>
    dbus_proxy(std::string bus, std::string name, std::string path, std::string iface,
               contract::bindings::EventEmitter events) override;
    std::unique_ptr<contract::Resource>
    dbus_watch_name(std::string bus, std::string name,
                    contract::bindings::EventEmitter events) override;
    std::unique_ptr<contract::Resource>
    dbus_objects(std::string bus, std::string name, std::string path,
                 std::optional<std::string> pick, contract::bindings::EventEmitter events) override;

private:
    Bridge& bridge_;
};

} // namespace lunebar::bridge
