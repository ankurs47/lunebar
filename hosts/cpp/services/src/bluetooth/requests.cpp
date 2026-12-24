// What the backend asks BlueZ. Each request waits for the client first. Connecting, disconnecting
// and pairing mark the device busy while they run and wait up to a minute. Errors are BlueZ's
// reasons.
#include "lunebar/core/error.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/services/bluetooth/bluez.hpp"
#include "lunebar/services/bluetooth/convert.hpp"

namespace lunebar::services::bluetooth {

namespace dbus = platform::dbus;

core::Task<void> Bluez::run(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                            std::shared_ptr<core::ReadyGate> ready, Request request) {
    try {
        co_await ready->wait(*scheduler, kReadyWithin, {});
    } catch (const core::Error&) {
        throw core::Error::failed("BlueZ isn't reachable");
    }
    switch (request.type) {
    case Request::Type::SetPowered:
        co_await set_powered(weak, scheduler, request.on);
        break;
    case Request::Type::SetTrusted:
        co_await set_trusted(weak, scheduler, std::move(request.device), request.on);
        break;
    case Request::Type::Connect:
        co_await call_device(weak, scheduler, std::move(request.device), "Connect");
        break;
    case Request::Type::Disconnect:
        co_await call_device(weak, scheduler, std::move(request.device), "Disconnect");
        break;
    case Request::Type::Pair:
        co_await pair(weak, scheduler, std::move(request.device));
        break;
    case Request::Type::Forget:
        co_await forget(weak, scheduler, std::move(request.device));
        break;
    }
}

Write Bluez::send(Request request) {
    if (!session_) {
        return []() -> Write {
            throw core::Error::failed("BlueZ isn't reachable");
            co_return;
        }();
    }
    return run(weak_from_this(), &scheduler_, session_->ready, std::move(request));
}

dbus::Proxy Bluez::proxy_of(const std::weak_ptr<Bluez>& weak, const std::string& path,
                            std::string_view iface, const char* missing) {
    const auto self = weak.lock();
    const auto client = self ? self->client() : nullptr;
    const auto found = client ? client->get_interface(path, std::string(iface)) : nullptr;
    auto proxy = std::dynamic_pointer_cast<Gio::DBus::Proxy>(found);
    if (!proxy) {
        throw core::Error::failed(missing);
    }
    return proxy;
}

std::string Bluez::adapter_at(const std::weak_ptr<Bluez>& weak) {
    const auto self = weak.lock();
    auto path = self && self->session_ ? adapter_path(self->session_->tree) : std::nullopt;
    if (!path) {
        throw core::Error::failed("no Bluetooth adapter");
    }
    return *path;
}

std::string Bluez::device_at(const std::weak_ptr<Bluez>& weak, const std::string& address) {
    const auto self = weak.lock();
    auto path = self && self->session_ ? device_path(self->session_->tree, address) : std::nullopt;
    if (!path) {
        throw core::Error::failed("no such device");
    }
    return *path;
}

core::Task<void> Bluez::set_powered(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                                    bool on) {
    const auto adapter =
        proxy_of(weak, adapter_at(weak), kAdapterInterface, "no Bluetooth adapter");
    co_await dbus::set_property(*scheduler, adapter, "Powered", Glib::Variant<bool>::create(on),
                                {});
}

core::Task<void> Bluez::set_trusted(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                                    std::string address, bool on) {
    const auto device =
        proxy_of(weak, device_at(weak, address), kDeviceInterface, "no such device");
    co_await dbus::set_property(*scheduler, device, "Trusted", Glib::Variant<bool>::create(on), {});
}

// Connects or disconnects, the device marked busy until the call ends.
core::Task<void> Bluez::call_device(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                                    std::string address, std::string method) {
    const auto device =
        proxy_of(weak, device_at(weak, address), kDeviceInterface, "no such device");
    const Busy busy(weak, address);
    (void)co_await dbus::call_on(*scheduler, device, std::move(method),
                                 Glib::VariantContainerBase(), {}, kLongCall);
}

// Pairs, then trusts it, so it may connect again on its own.
core::Task<void> Bluez::pair(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                             std::string address) {
    const auto device =
        proxy_of(weak, device_at(weak, address), kDeviceInterface, "no such device");
    const Busy busy(weak, address);
    (void)co_await dbus::call_on(*scheduler, device, "Pair", Glib::VariantContainerBase(), {},
                                 kLongCall);
    co_await dbus::set_property(*scheduler, device, "Trusted", Glib::Variant<bool>::create(true),
                                {});
}

// Removes the device and its pairing, through the adapter.
core::Task<void> Bluez::forget(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                               std::string address) {
    const auto path = device_at(weak, address);
    const auto adapter =
        proxy_of(weak, adapter_at(weak), kAdapterInterface, "no Bluetooth adapter");
    const auto object = Glib::Variant<Glib::DBusObjectPathString>::create(path);
    (void)co_await dbus::call_on(*scheduler, adapter, "RemoveDevice",
                                 Glib::VariantContainerBase::create_tuple(object), {});
}

} // namespace lunebar::services::bluetooth
