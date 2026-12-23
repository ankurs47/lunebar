// What the backend asks NetworkManager. Every request waits for the connection first, then calls
// NetworkManager and, where the outcome comes later, waits for it (waits.hpp). Passwords go in the
// call's settings over D-Bus, never on a command line. Errors are reasons a person can read.
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/services/network/networkmanager.hpp"
#include "lunebar/services/network/profiles.hpp"

namespace lunebar::services::network {

namespace dbus = platform::dbus;

namespace {

using Path = Glib::DBusObjectPathString;
using Variants = std::vector<Glib::VariantBase>;
using Entries = std::map<Glib::ustring, Glib::VariantBase>;

constexpr auto kName = "org.freedesktop.NetworkManager";
constexpr auto kProfileIface = "org.freedesktop.NetworkManager.Settings.Connection";

Glib::VariantBase object(const std::string& path) {
    if (g_variant_is_object_path(path.c_str()) == 0) {
        throw core::Error::failed("not an object path: " + path);
    }
    return Glib::Variant<Path>::create(Path(path));
}

Glib::VariantContainerBase tuple(const Variants& values) {
    return Glib::VariantContainerBase::create_tuple(values);
}

Glib::VariantBase settings_variant(const AllSettings& all) {
    std::map<Glib::ustring, Entries> converted;
    for (const auto& [setting, properties] : all) {
        auto& entries = converted[setting];
        for (const auto& [name, value] : properties) {
            entries.emplace(name, value);
        }
    }
    return Glib::Variant<std::map<Glib::ustring, Entries>>::create(converted);
}

// The path a reply's first object path is.
std::string path_in(const Glib::VariantContainerBase& reply, std::size_t at) {
    Glib::Variant<Path> path;
    if (at >= reply.get_n_children() || reply.get_child(at).get_type_string() != "o") {
        throw core::Error::failed("NetworkManager gave no connection");
    }
    reply.get_child(path, at);
    return std::string(path.get());
}

// `ProfileCalls` over NetworkManager's D-Bus, for the device and access point a join uses.
class DBusProfiles final : public ProfileCalls {
public:
    DBusProfiles(core::Scheduler& scheduler, dbus::Proxy root, std::string device,
                 std::string access_point)
        : scheduler_(scheduler), root_(std::move(root)), device_(std::move(device)),
          access_point_(std::move(access_point)) {}

    core::Task<std::pair<std::string, std::string>>
    add_and_activate(AllSettings settings) override {
        const auto reply = co_await dbus::call_on(
            scheduler_, root_, "AddAndActivateConnection",
            tuple({settings_variant(settings), object(device_), object(access_point_)}), {});
        co_return std::pair(path_in(reply, 0), path_in(reply, 1));
    }

    core::Task<std::string> activate(std::string profile) override {
        const auto reply = co_await dbus::call_on(
            scheduler_, root_, "ActivateConnection",
            tuple({object(profile), object(device_), object(access_point_)}), {});
        co_return path_in(reply, 0);
    }

    core::Task<void> remove(std::string profile) override {
        (void)co_await dbus::call(
            scheduler_, root_->get_connection(),
            {.name = kName, .path = std::move(profile), .iface = kProfileIface}, "Delete",
            Glib::VariantContainerBase(), dbus::CallMode::NoAutoStart, {});
    }

private:
    core::Scheduler& scheduler_;
    dbus::Proxy root_;
    std::string device_;
    std::string access_point_;
};

} // namespace

core::Task<void> NetworkManager::run(std::weak_ptr<NetworkManager> weak, core::Scheduler* scheduler,
                                     std::shared_ptr<core::ReadyGate> ready, Request request) {
    try {
        co_await ready->wait(*scheduler, kReadyWithin, {});
    } catch (const core::Error& error) {
        throw error.kind() == core::ErrorKind::TimedOut
            ? core::Error::failed("NetworkManager isn't running")
            : error;
    }
    switch (request.type) {
    case Request::Type::SetWifi:
        co_await set_wifi(weak, scheduler, request.on);
        break;
    case Request::Type::Scan:
        co_await scan(weak, scheduler);
        break;
    case Request::Type::Join:
        co_await join(weak, scheduler, std::move(request.target), std::move(request.password));
        break;
    case Request::Type::Forget:
        co_await forget(weak, scheduler, std::move(request.target));
        break;
    case Request::Type::Deactivate:
        co_await deactivate(weak, scheduler, std::move(request.target));
        break;
    case Request::Type::Activate:
        co_await activate(weak, scheduler, std::move(request.target));
        break;
    case Request::Type::DeactivateProfile:
        co_await deactivate_profile(weak, scheduler, std::move(request.target));
        break;
    }
}

Write NetworkManager::send(Request request) {
    if (!session_) {
        return []() -> Write {
            throw core::Error::failed("NetworkManager isn't followed");
            co_return;
        }();
    }
    // Joins the gate now, not on the first poll: the request is the session's from here.
    return run(weak_from_this(), &scheduler_, session_->ready, std::move(request));
}

// Waits for `until`, checked against the model now first: a fast activation may have finished
// before NetworkManager's reply arrived.
core::Task<void> NetworkManager::wait_for(std::weak_ptr<NetworkManager> weak, Until until) {
    std::optional<core::Task<void>> wait;
    if (const auto self = weak.lock(); self && self->session_) {
        wait.emplace(self->session_->waits.until(std::move(until), self->model()));
    }
    if (!wait) {
        throw core::Error::failed("stopped following NetworkManager");
    }
    co_await std::move(*wait);
}

dbus::Proxy NetworkManager::root_of(const std::weak_ptr<NetworkManager>& weak) {
    const auto self = weak.lock();
    auto root = self ? self->root_proxy() : dbus::Proxy();
    if (!root) {
        throw core::Error::failed("NetworkManager isn't running");
    }
    return root;
}

core::Task<void> NetworkManager::set_wifi(std::weak_ptr<NetworkManager> weak,
                                          core::Scheduler* scheduler, bool on) {
    co_await dbus::set_property(*scheduler, root_of(weak), "WirelessEnabled",
                                Glib::Variant<bool>::create(on), {});
}

// Asks each Wi-Fi device to scan, then waits for the results. A device that refuses (it scanned
// moments ago) has fresh results already.
core::Task<void> NetworkManager::scan(std::weak_ptr<NetworkManager> weak,
                                      core::Scheduler* scheduler) {
    std::vector<dbus::Proxy> devices;
    std::int64_t before = -1;
    if (const auto self = weak.lock()) {
        for (const auto& path : self->kinds_.wireless->paths()) {
            if (auto device = self->kinds_.wireless->get(path)) {
                devices.push_back(std::move(device));
            }
        }
        before = last_scan(self->model());
    }
    if (devices.empty()) {
        throw core::Error::failed("no Wi-Fi device");
    }
    bool asked = false;
    for (const auto& device : devices) {
        try {
            (void)co_await dbus::call_on(*scheduler, device, "RequestScan",
                                         tuple({Glib::Variant<Entries>::create({})}), {});
            asked = true;
        } catch (const core::Error& error) {
            // Refused: it scanned moments ago.
            core::log_debug("network", "a scan was refused: {}", error.what());
        }
    }
    if (asked) {
        co_await wait_for(weak, Until::scanned(before));
    }
}

// Joins `ssid`: its saved profile if there is one, else a new profile from the network's security
// and `password`. Ends once the connection is up.
core::Task<void> NetworkManager::join(std::weak_ptr<NetworkManager> weak,
                                      core::Scheduler* scheduler, std::string ssid,
                                      std::optional<std::string> password) {
    const auto model = [&] {
        const auto self = weak.lock();
        return self ? self->model() : Model();
    }();
    const auto root = root_of(weak);
    const auto seen = strongest(model, ssid);
    std::string device = seen ? seen->device : std::string();
    if (device.empty() && !model.wireless.empty()) {
        device = model.wireless.begin()->first;
    }
    if (device.empty()) {
        throw core::Error::failed("no Wi-Fi device");
    }
    const auto saved = std::ranges::find_if(
        model.profiles, [&](const auto& profile) { return profile.second.ssid == ssid; });
    JoinTarget target;
    if (saved != model.profiles.end()) {
        target = saved->first;
    } else {
        auto fresh = new_wifi(ssid, seen ? seen->security : "open", password);
        if (!fresh) {
            throw core::Error::failed(fresh.error());
        }
        target = std::move(*fresh);
    }
    const auto calls = std::make_shared<DBusProfiles>(*scheduler, root, std::move(device),
                                                      seen ? seen->access_point : "/");
    co_await network::join(calls, std::move(target), [weak](std::string active) {
        return wait_for(weak, Until::activated(std::move(active)));
    });
}

// Deletes every saved profile for `ssid`. NetworkManager's removal signals update `known`; an
// active connection on one goes down with it.
core::Task<void> NetworkManager::forget(std::weak_ptr<NetworkManager> weak,
                                        core::Scheduler* scheduler, std::string ssid) {
    std::vector<std::string> saved;
    dbus::Proxy root;
    if (const auto self = weak.lock()) {
        for (const auto& [path, profile] : self->model().profiles) {
            if (profile.ssid == ssid) {
                saved.push_back(path);
            }
        }
        root = self->root_proxy();
    }
    if (saved.empty()) {
        throw core::Error::failed("not saved");
    }
    if (!root) {
        throw core::Error::failed("NetworkManager isn't running");
    }
    co_await remove_all(
        std::make_shared<DBusProfiles>(*scheduler, root, std::string(), std::string()),
        std::move(saved));
}

core::Task<void> NetworkManager::deactivate(std::weak_ptr<NetworkManager> weak,
                                            core::Scheduler* scheduler, std::string active) {
    (void)co_await dbus::call_on(*scheduler, root_of(weak), "DeactivateConnection",
                                 tuple({object(active)}), {});
}

// Activates the profile `uuid` on whatever device NetworkManager picks, and waits for it.
core::Task<void> NetworkManager::activate(std::weak_ptr<NetworkManager> weak,
                                          core::Scheduler* scheduler, std::string uuid) {
    std::string profile;
    dbus::Proxy root;
    if (const auto self = weak.lock()) {
        for (const auto& [path, settings] : self->model().profiles) {
            if (settings.uuid == uuid) {
                profile = path;
            }
        }
        root = self->root_proxy();
    }
    if (profile.empty()) {
        throw core::Error::failed("no such profile");
    }
    if (!root) {
        throw core::Error::failed("NetworkManager isn't running");
    }
    const auto reply =
        co_await dbus::call_on(*scheduler, root, "ActivateConnection",
                               tuple({object(profile), object("/"), object("/")}), {});
    co_await wait_for(weak, Until::activated(path_in(reply, 0)));
}

core::Task<void> NetworkManager::deactivate_profile(std::weak_ptr<NetworkManager> weak,
                                                    core::Scheduler* scheduler, std::string uuid) {
    std::string active;
    if (const auto self = weak.lock()) {
        for (const auto& [path, properties] : self->model().active) {
            if (dbus::property_as<Glib::ustring>(properties, "Uuid") == uuid) {
                active = path;
            }
        }
    }
    if (active.empty()) {
        throw core::Error::failed("not active");
    }
    co_await deactivate(std::move(weak), scheduler, std::move(active));
}

} // namespace lunebar::services::network
