#include "lunebar/platform/dbus/watched_proxy.hpp"

#include <utility>

namespace lunebar::platform::dbus {

void WatchedProxy::disconnect() noexcept {
    for (auto& connection : connections_) {
        connection.disconnect();
    }
    connections_.clear();
}

WatchedProxy::~WatchedProxy() {
    disconnect();
}

WatchedProxy& WatchedProxy::operator=(WatchedProxy&& other) noexcept {
    if (this != &other) {
        disconnect();
        proxy_ = std::move(other.proxy_);
        connections_ = std::move(other.connections_);
    }
    return *this;
}

WatchedProxy&& WatchedProxy::on_properties_changed(Changed changed) && {
    // A new owner has all its properties to tell again, so that reports as a change too.
    const auto shared = std::make_shared<Changed>(std::move(changed));
    connections_.push_back(proxy_->signal_properties_changed().connect(
        [shared](const Gio::DBus::Proxy::MapChangedProperties& properties,
                 const std::vector<Glib::ustring>&) { (*shared)(properties); }));
    connections_.push_back(
        proxy_->property_g_name_owner().signal_changed().connect([shared] { (*shared)({}); }));
    return std::move(*this);
}

WatchedProxy&& WatchedProxy::on_properties_changed(std::function<void()> changed) && {
    return std::move(*this).on_properties_changed(
        Changed([changed = std::move(changed)](const Gio::DBus::Proxy::MapChangedProperties&) {
            changed();
        }));
}

WatchedProxy&& WatchedProxy::on_owner_changed(std::function<void(bool)> changed) && {
    // Not owned by the connection: the proxy outlives it, and it goes with the proxy.
    auto* const raw = proxy_.get();
    connections_.push_back(proxy_->property_g_name_owner().signal_changed().connect(
        [raw, changed = std::move(changed)] { changed(!raw->get_name_owner().empty()); }));
    return std::move(*this);
}

WatchedProxy&& WatchedProxy::on_signal(Signal signal) && {
    connections_.push_back(proxy_->signal_signal().connect(
        [signal = std::move(signal)](const Glib::ustring&, const Glib::ustring& name,
                                     const Glib::VariantContainerBase& parameters) {
            signal(name.raw(), parameters);
        }));
    return std::move(*this);
}

} // namespace lunebar::platform::dbus
