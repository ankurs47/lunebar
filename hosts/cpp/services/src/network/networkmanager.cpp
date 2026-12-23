#include "lunebar/services/network/networkmanager.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"

namespace lunebar::services::network {

namespace dbus = platform::dbus;

namespace {

constexpr auto kName = "org.freedesktop.NetworkManager";
constexpr auto kSettingsIface = "org.freedesktop.NetworkManager.Settings";

dbus::Object root_object() {
    return {.name = kName, .path = "/org/freedesktop/NetworkManager", .iface = kName};
}

dbus::Object settings_object() {
    return {
        .name = kName, .path = "/org/freedesktop/NetworkManager/Settings", .iface = kSettingsIface};
}

} // namespace

NetworkManager::Session::~Session() {
    ready->mark_failed(core::Error::failed("stopped following NetworkManager"));
    waits.fail_all("stopped following NetworkManager");
}

std::shared_ptr<NetworkManager> NetworkManager::make(core::Scheduler& scheduler,
                                                     core::ThreadPool& pool, dbus::Bus bus,
                                                     std::filesystem::path counters) {
    const std::shared_ptr<NetworkManager> manager(
        new NetworkManager(scheduler, pool, bus, std::move(counters)));
    const auto refresh = [weak = std::weak_ptr(manager)] {
        if (const auto self = weak.lock()) {
            self->refresh();
        }
    };
    const auto kind = [&](const char* iface, dbus::ProxySet::Hook hook = {}) {
        return dbus::ProxySet::make(scheduler, bus, kName, iface, refresh, std::move(hook));
    };
    auto& kinds = manager->kinds_;
    kinds.devices = kind("org.freedesktop.NetworkManager.Device");
    kinds.wireless = kind("org.freedesktop.NetworkManager.Device.Wireless");
    kinds.active = kind("org.freedesktop.NetworkManager.Connection.Active");
    kinds.ip4 = kind("org.freedesktop.NetworkManager.IP4Config");
    kinds.access_points = kind("org.freedesktop.NetworkManager.AccessPoint");
    kinds.profiles =
        kind("org.freedesktop.NetworkManager.Settings.Connection",
             [weak = std::weak_ptr(manager)](const std::string& path, dbus::WatchedProxy watched) {
                 if (const auto self = weak.lock()) {
                     return self->profile_hook(path, std::move(watched));
                 }
                 return watched;
             });
    manager->watch_name();
    return manager;
}

NetworkManager::~NetworkManager() = default;

// `available` is NetworkManager owning its name, watched for the backend's life.
void NetworkManager::watch_name() {
    watch_ = dbus::NameWatch::on_bus(
        scheduler_, bus_, kName, [weak = weak_from_this()](std::optional<std::string_view> owner) {
            if (const auto self = weak.lock()) {
                self->snapshot_.available = owner.has_value();
                self->notifier_.notify();
            }
        });
}

dbus::Proxy NetworkManager::root_proxy() const {
    return session_ && session_->root ? session_->root->proxy() : dbus::Proxy();
}

dbus::Proxy NetworkManager::settings_proxy() const {
    return session_ && session_->settings_root ? session_->settings_root->proxy() : dbus::Proxy();
}

void NetworkManager::follow(const Follow& follow) {
    const auto was = std::exchange(follow_, follow);
    if (follow.any() && !session_) {
        start();
    } else if (!follow.any() && session_) {
        stop();
    }
    if (follow.networks != was.networks) {
        follow_networks(follow.networks);
    }
    if (follow.rates != was.rates) {
        follow_rates(follow.rates);
    }
    if (follow != was) {
        refresh();
    }
}

void NetworkManager::start() {
    session_ = std::make_unique<Session>(scheduler_);
    session_->opening.spawn(open_root, weak_from_this(), &scheduler_, bus_, true);
    session_->opening.spawn(open_root, weak_from_this(), &scheduler_, bus_, false);
}

void NetworkManager::stop() {
    // A scope must not be freed from inside its own child: this may run in one.
    session_->opening.request_stop();
    session_->fetching.request_stop();
    session_->scanning.request_stop();
    if (session_->counting) {
        session_->counting->request_stop();
    }
    session_->root.reset();
    session_->settings_root.reset();
    scheduler_.post([session = std::move(session_)] {});
    for (const auto* kind : kinds_.all()) {
        (*kind)->clear();
    }
    settings_.clear();
    rates_.reset();
}

core::Task<void> NetworkManager::open_root(std::stop_token stop, std::weak_ptr<NetworkManager> weak,
                                           core::Scheduler* scheduler, dbus::Bus bus,
                                           bool is_root) {
    dbus::Proxy proxy;
    try {
        proxy = co_await dbus::make_proxy(*scheduler, std::move(bus),
                                          is_root ? root_object() : settings_object(), stop);
    } catch (const core::Error& error) {
        if (!stop.stop_requested()) {
            core::log_warn("network", "can't reach NetworkManager: {}", error.what());
        }
        co_return;
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        self->connected(dbus::WatchedProxy(std::move(proxy)), is_root);
    }
}

void NetworkManager::connected(dbus::WatchedProxy proxy, bool is_root) {
    if (!session_) {
        return;
    }
    auto wired =
        std::move(proxy).on_properties_changed(std::function<void()>([weak = weak_from_this()] {
            if (const auto self = weak.lock()) {
                self->refresh();
            }
        }));
    (is_root ? session_->root : session_->settings_root).emplace(std::move(wired));
    refresh();
}

// A new profile proxy: fetch its settings now and whenever NetworkManager says they changed.
dbus::WatchedProxy NetworkManager::profile_hook(const std::string& path,
                                                dbus::WatchedProxy watched) {
    fetch_settings(path, watched.proxy());
    return std::move(watched).on_signal(
        [weak = weak_from_this(), path](std::string_view signal,
                                        const Glib::VariantContainerBase& /*parameters*/) {
            const auto self = weak.lock();
            if (!self || signal != "Updated") {
                return;
            }
            if (const auto proxy = self->kinds_.profiles->get(path)) {
                self->fetch_settings(path, proxy);
            }
        });
}

bool NetworkManager::loaded() const {
    if (!session_ || !session_->root || !session_->settings_root) {
        return false;
    }
    const auto& kinds = kinds_.all();
    if (!std::ranges::all_of(kinds, [](const auto* kind) { return (*kind)->settled(); })) {
        return false;
    }
    return std::ranges::all_of(kinds_.profiles->paths(),
                               [&](const auto& path) { return settings_.contains(path); });
}

} // namespace lunebar::services::network
