#pragma once

#include "lunebar/platform/dbus/call.hpp"

#include <sigc++/connection.h>

#include <functional>
#include <string_view>
#include <vector>

namespace lunebar::platform::dbus {

/// A proxy and the handlers connected to it: dropping this disconnects them and lets the proxy
/// go, so nothing is called after.
class WatchedProxy {
public:
    using Changed = std::function<void(const Gio::DBus::Proxy::MapChangedProperties&)>;
    using Signal = std::function<void(std::string_view signal, const Glib::VariantContainerBase&)>;

    explicit WatchedProxy(Proxy proxy) : proxy_(std::move(proxy)) {}
    ~WatchedProxy();

    WatchedProxy(WatchedProxy&&) noexcept = default;
    WatchedProxy& operator=(WatchedProxy&&) noexcept;
    WatchedProxy(const WatchedProxy&) = delete;
    WatchedProxy& operator=(const WatchedProxy&) = delete;

    [[nodiscard]] const Proxy& proxy() const noexcept { return proxy_; }

    /// Calls `changed` with the properties that changed (none, when the name's owner did).
    WatchedProxy&& on_properties_changed(Changed changed) &&;
    /// As above, for those that only want to know that something did.
    WatchedProxy&& on_properties_changed(std::function<void()> changed) &&;
    WatchedProxy&& on_owner_changed(std::function<void(bool owned)> changed) &&;
    WatchedProxy&& on_signal(Signal signal) &&;

private:
    void disconnect() noexcept;

    Proxy proxy_;
    std::vector<sigc::connection> connections_;
};

} // namespace lunebar::platform::dbus
