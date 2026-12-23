#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/services/network/networkmanager.hpp"

namespace lunebar::services::network {

namespace dbus = platform::dbus;

namespace {

using AllSettingsVariant =
    Glib::Variant<std::map<Glib::ustring, std::map<Glib::ustring, Glib::VariantBase>>>;

// Each object's cached properties, by path.
std::map<std::string, Properties> properties_of(const dbus::ProxySet& set) {
    std::map<std::string, Properties> found;
    for (const auto& path : set.paths()) {
        if (const auto proxy = set.get(path)) {
            found.emplace(path, dbus::cached_all(*proxy));
        }
    }
    return found;
}

// A `GetSettings` reply (`(a{sa{sv}})`) as the settings that matter.
std::optional<Settings> settings_from(const Glib::VariantContainerBase& reply) {
    if (reply.get_type_string() != "(a{sa{sv}})") {
        return std::nullopt;
    }
    AllSettingsVariant all;
    reply.get_child(all, 0);
    AllSettings unboxed;
    for (const auto& [setting, entries] : all.get()) {
        auto& properties = unboxed[std::string(setting)];
        for (const auto& [name, value] : entries) {
            properties.emplace(std::string(name), dbus::unboxed(value));
        }
    }
    return settings_of(unboxed);
}

} // namespace

Model NetworkManager::model() const {
    Model model;
    if (const auto root = root_proxy()) {
        model.available = !root->get_name_owner().empty();
        model.root = dbus::cached_all(*root);
    }
    model.devices = properties_of(*kinds_.devices);
    model.wireless = properties_of(*kinds_.wireless);
    model.active = properties_of(*kinds_.active);
    model.ip4 = properties_of(*kinds_.ip4);
    model.access_points = properties_of(*kinds_.access_points);
    const auto profiles = kinds_.profiles->paths();
    for (const auto& [path, settings] : settings_) {
        if (settings && profiles.contains(path)) {
            model.profiles.emplace(path, *settings);
        }
    }
    return model;
}

// Queues one `reconcile` on an idle. A burst of changes (every property of every object followed,
// on connect) builds the model once, not once per change. From idle also because `follow` runs
// inside a reader's lease, and a snapshot published there would land in the middle of that
// reader's computation.
void NetworkManager::refresh() {
    if (std::exchange(refresh_queued_, true)) {
        return;
    }
    refresh_idle_ =
        core::ScopedTimer(scheduler_, scheduler_.idle(core::IdlePriority::Default, [this] {
            refresh_queued_ = false;
            reconcile();
        }));
}

// Follows what the model names, then publishes what it makes. New proxies call back here.
void NetworkManager::reconcile() {
    if (!root_proxy()) {
        return;
    }
    const auto model = this->model();
    sync(model);
    scan_if_due();
    publish(model);
    if (loaded()) {
        session_->ready->mark_ready();
    }
    session_->waits.check(model);
    notifier_.notify();
}

// The model's snapshot, keeping the rates and, while the networks feed is stopped (which follows
// only the active network), the networks.
void NetworkManager::publish(const Model& model) {
    auto next = snapshot_of(model);
    if (model.available) {
        next.rx_rate = snapshot_.rx_rate;
        next.tx_rate = snapshot_.tx_rate;
        if (!follow_.networks) {
            next.networks = snapshot_.networks;
        }
    }
    snapshot_ = std::move(next);
}

void NetworkManager::sync(const Model& model) {
    const auto wanted = network::wanted(model, follow_.networks);
    kinds_.devices->sync(wanted.devices);
    kinds_.wireless->sync(wanted.wireless);
    kinds_.active->sync(wanted.active);
    kinds_.ip4->sync(wanted.ip4);
    kinds_.access_points->sync(wanted.access_points);
    const auto profiles = profile_paths();
    kinds_.profiles->sync(profiles);
    std::erase_if(settings_, [&](const auto& entry) { return !profiles.contains(entry.first); });
}

// The profiles NetworkManager's settings list.
std::set<std::string> NetworkManager::profile_paths() const {
    const auto proxy = settings_proxy();
    if (!proxy) {
        return {};
    }
    const auto paths = paths_of(dbus::cached_all(*proxy), "Connections");
    return {paths.begin(), paths.end()};
}

// Fetches the profile at `path`'s settings, then refreshes.
void NetworkManager::fetch_settings(const std::string& path, const dbus::Proxy& proxy) {
    if (session_) {
        session_->fetching.spawn(&NetworkManager::read_settings, weak_from_this(), &scheduler_,
                                 path, proxy);
    }
}

core::Task<void> NetworkManager::read_settings(std::stop_token stop,
                                               std::weak_ptr<NetworkManager> weak,
                                               core::Scheduler* scheduler, std::string path,
                                               dbus::Proxy proxy) {
    std::optional<Settings> settings;
    try {
        settings = settings_from(co_await dbus::call_on(*scheduler, std::move(proxy), "GetSettings",
                                                        Glib::VariantContainerBase(), stop));
    } catch (const core::Error& error) {
        if (stop.stop_requested()) {
            co_return;
        }
        core::log_debug("network", "can't read the profile at {}: {}", path, error.what());
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        self->settings_read(path, std::move(settings));
    }
}

// A profile that can't be read is recorded as none, so it counts as fetched; one no longer
// followed when the reply comes is dropped.
void NetworkManager::settings_read(const std::string& path, std::optional<Settings> settings) {
    if (!kinds_.profiles->get(path)) {
        return;
    }
    settings_[path] = std::move(settings);
    refresh();
}

} // namespace lunebar::services::network
