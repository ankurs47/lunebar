#include "lunebar/services/battery/upower.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/services/battery/convert.hpp"

#include <algorithm>

namespace lunebar::services::battery {

namespace dbus = platform::dbus;

namespace {

constexpr auto kName = "org.freedesktop.UPower";
constexpr auto kDisplay = "/org/freedesktop/UPower/devices/DisplayDevice";
constexpr auto kDevice = "org.freedesktop.UPower.Device";

dbus::Object root() {
    return {.name = kName, .path = "/org/freedesktop/UPower", .iface = kName};
}

// The path a `DeviceAdded` or `DeviceRemoved` carries.
std::optional<std::string> announced(const Glib::VariantContainerBase& parameters) {
    if (parameters.get_type_string() != "(o)") {
        return std::nullopt;
    }
    Glib::Variant<Glib::DBusObjectPathString> path;
    parameters.get_child(path, 0);
    return std::string(path.get());
}

} // namespace

std::shared_ptr<UPower> UPower::make(core::Scheduler& scheduler, dbus::Bus bus) {
    const std::shared_ptr<UPower> upower(new UPower(scheduler, std::move(bus)));
    upower->devices_ = dbus::ProxySet::make(scheduler, upower->bus_, kName, kDevice,
                                            [weak = std::weak_ptr(upower)] {
                                                if (const auto self = weak.lock()) {
                                                    self->refresh();
                                                }
                                            });
    return upower;
}

void UPower::follow(const bool& follow) {
    if (follow && !session_) {
        start();
    } else if (!follow && session_) {
        stop();
    }
}

void UPower::start() {
    session_ = std::make_unique<Session>();
    follow_devices();
    session_->opening.spawn(open_root, weak_from_this(), &scheduler_, bus_);
}

void UPower::stop() {
    // A scope must not be freed from inside its own child: this may run in one.
    session_->root.reset();
    session_->opening.request_stop();
    if (session_->listing) {
        session_->listing->request_stop();
    }
    scheduler_.post([session = std::move(session_)] {});
    devices_->clear();
}

core::Task<void> UPower::open_root(std::stop_token stop, std::weak_ptr<UPower> weak,
                                   core::Scheduler* scheduler, dbus::Bus bus) {
    dbus::Proxy proxy;
    try {
        proxy = co_await dbus::make_proxy(*scheduler, std::move(bus), root(), stop);
    } catch (const core::Error& error) {
        if (!stop.stop_requested()) {
            core::log_warn("battery", "can't reach UPower: {}", error.what());
        }
        co_return;
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        self->connected(dbus::WatchedProxy(std::move(proxy)));
    }
}

void UPower::connected(dbus::WatchedProxy proxy) {
    const std::weak_ptr<UPower> weak = weak_from_this();
    const auto upgraded = [weak](auto act) {
        return [weak, act](auto&&... args) {
            if (const auto self = weak.lock()) {
                act(*self, std::forward<decltype(args)>(args)...);
            }
        };
    };
    auto wired =
        std::move(proxy)
            .on_properties_changed(
                std::function<void()>(upgraded([](UPower& self) { self.refresh(); })))
            .on_owner_changed(upgraded([](UPower& self, bool owned) { self.owner_changed(owned); }))
            .on_signal(upgraded([](UPower& self, std::string_view signal,
                                   const Glib::VariantContainerBase& parameters) {
                self.signal(signal, parameters);
            }));
    const bool owned = !wired.proxy()->get_name_owner().empty();
    session_->root.emplace(std::move(wired));
    owner_changed(owned);
}

// Each owner lists its own devices: the list asked of an earlier one is abandoned.
void UPower::owner_changed(bool owned) {
    if (!session_) {
        return;
    }
    if (session_->listing) {
        session_->listing->request_stop();
        scheduler_.post([old = std::move(session_->listing)] {});
    }
    session_->listed.clear();
    session_->removed.clear();
    follow_devices();
    if (owned) {
        list_devices();
    } else {
        refresh();
    }
}

void UPower::signal(std::string_view signal, const Glib::VariantContainerBase& parameters) {
    const auto path = announced(parameters);
    if (!path || !session_) {
        return;
    }
    if (signal == "DeviceAdded") {
        session_->removed.erase(*path);
        session_->listed.insert(*path);
        follow_devices();
    } else if (signal == "DeviceRemoved") {
        session_->listed.erase(*path);
        session_->removed.insert(*path);
        follow_devices();
        refresh();
    }
}

void UPower::list_devices() {
    if (!session_ || !session_->root) {
        return;
    }
    session_->listing = std::make_unique<core::TaskScope>();
    session_->listing->spawn(ask_for_devices, weak_from_this(), &scheduler_,
                             session_->root->proxy()->get_connection());
}

core::Task<void> UPower::ask_for_devices(std::stop_token stop, std::weak_ptr<UPower> weak,
                                         core::Scheduler* scheduler, dbus::Connection connection) {
    std::vector<Glib::DBusObjectPathString> paths;
    try {
        const auto reply =
            co_await dbus::call(*scheduler, std::move(connection), root(), "EnumerateDevices", {},
                                dbus::CallMode::NoAutoStart, stop);
        if (reply.get_type_string() == "(ao)") {
            Glib::Variant<std::vector<Glib::DBusObjectPathString>> list;
            reply.get_child(list, 0);
            paths = list.get();
        }
    } catch (const core::Error& error) {
        if (!stop.stop_requested()) {
            core::log_warn("battery", "UPower didn't list its devices: {}", error.what());
        }
        co_return;
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        self->add_listed(paths);
    }
}

// A device removed while the list was on its way is left out.
void UPower::add_listed(const std::vector<Glib::DBusObjectPathString>& paths) {
    if (!session_) {
        return;
    }
    for (const auto& path : paths) {
        if (!session_->removed.contains(std::string(path))) {
            session_->listed.insert(std::string(path));
        }
    }
    follow_devices();
    // The display device's proxy may have finished before the root's, and a list with nothing new
    // makes no proxy to tell us: this is the snapshot's first chance.
    refresh();
}

// The display device is always followed; it has no properties while UPower has no owner.
void UPower::follow_devices() {
    std::set<std::string> wanted;
    if (session_) {
        wanted = session_->listed;
    }
    wanted.insert(kDisplay);
    devices_->sync(wanted);
}

std::optional<Device> UPower::device(const std::string& id) const {
    const auto proxy = devices_->get(id);
    return proxy ? device_of(id, dbus::cached_all(*proxy)) : std::nullopt;
}

// Stopped, the snapshot stays as it was.
void UPower::refresh() {
    if (!session_ || !session_->root) {
        return;
    }
    const auto on_battery = dbus::cached_property(*session_->root->proxy(), "OnBattery");
    Snapshot snapshot;
    if (on_battery && on_battery.is_of_type(Glib::Variant<bool>::variant_type())) {
        snapshot.on_battery =
            Glib::VariantBase::cast_dynamic<Glib::Variant<bool>>(on_battery).get();
    }
    snapshot.display = device(kDisplay);
    for (const auto& id : devices_->paths()) {
        if (id == kDisplay) {
            continue;
        }
        if (auto found = device(id)) {
            snapshot.devices.push_back(std::move(*found));
        }
    }
    // Published values are compared there, so an unchanged snapshot sends nothing.
    snapshot_ = std::move(snapshot);
    notifier_.notify();
}

bool UPower::ready() const {
    return session_ && session_->root && devices_->settled();
}

dbus::Proxy UPower::root_proxy() const {
    return session_ && session_->root ? session_->root->proxy() : dbus::Proxy();
}

} // namespace lunebar::services::battery
