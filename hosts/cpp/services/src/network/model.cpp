#include "lunebar/services/network/model.hpp"

#include <algorithm>
#include <ranges>

namespace lunebar::services::network {

namespace dbus = platform::dbus;
using dbus::property_as;
using dbus::property_text;

namespace {

constexpr std::uint32_t kWifiDevice = 2;

using Path = Glib::DBusObjectPathString;
using Record = std::map<Glib::ustring, Glib::VariantBase>;

// NM_802_11_AP_SEC_KEY_MGMT_*, in WpaFlags and RsnFlags.
constexpr std::uint32_t kKeyPsk = 0x100;
constexpr std::uint32_t kKey8021x = 0x200;
constexpr std::uint32_t kKeySae = 0x400;
constexpr std::uint32_t kKeyEapSuiteB = 0x2000;
// NM_802_11_AP_FLAGS_PRIVACY: encryption without WPA, which is WEP.
constexpr std::uint32_t kPrivacy = 0x1;

// NM_ACTIVE_CONNECTION's `Type`s that are not connections a person made: loopback and Wi-Fi P2P
// are NetworkManager's own bookkeeping.
bool is_link(const Model& model, const std::string& path) {
    const auto found = model.active.find(path);
    if (found == model.active.end()) {
        return false;
    }
    const auto type = property_as<Glib::ustring>(found->second, "Type");
    return type && *type != "loopback" && *type != "wifi-p2p";
}

std::string text_of(const Properties& properties, const std::string& name) {
    return std::string(property_as<Glib::ustring>(properties, name).value_or(""));
}

template <typename T>
std::optional<T> number_of(const std::map<std::string, Properties>& objects,
                           const std::string& path, const std::string& name) {
    const auto found = objects.find(path);
    return found == objects.end() ? std::nullopt : property_as<T>(found->second, name);
}

// A record list property (`aa{sv}`) as properties.
std::vector<Properties> records(const Properties& properties, const std::string& name) {
    std::vector<Properties> found;
    for (const auto& record :
         property_as<std::vector<Record>>(properties, name).value_or(std::vector<Record>{})) {
        Properties each;
        for (const auto& [key, value] : record) {
            each.emplace(std::string(key), dbus::unboxed(value));
        }
        found.push_back(std::move(each));
    }
    return found;
}

std::vector<std::string> addresses_of(const Properties& ip4) {
    std::vector<std::string> found;
    for (const auto& record : records(ip4, "AddressData")) {
        const auto address = property_as<Glib::ustring>(record, "address");
        const auto prefix = property_as<std::uint32_t>(record, "prefix");
        if (address && prefix) {
            found.push_back(std::format("{}/{}", std::string(*address), *prefix));
        }
    }
    return found;
}

std::vector<std::string> nameservers_of(const Properties& ip4) {
    std::vector<std::string> found;
    for (const auto& record : records(ip4, "NameserverData")) {
        if (const auto address = property_as<Glib::ustring>(record, "address")) {
            found.emplace_back(*address);
        }
    }
    return found;
}

std::optional<std::string> text_if_any(const Properties* properties, const std::string& name) {
    return properties == nullptr ? std::nullopt : property_text(*properties, name);
}

const Properties* find(const std::map<std::string, Properties>& objects,
                       const std::optional<std::string>& path) {
    if (!path) {
        return nullptr;
    }
    const auto found = objects.find(*path);
    return found == objects.end() ? nullptr : &found->second;
}

std::optional<Link> link_of(const Model& model, const std::string& id) {
    const auto found = model.active.find(id);
    if (found == model.active.end()) {
        return std::nullopt;
    }
    const auto& active = found->second;
    const auto devices = paths_of(active, "Devices");
    const auto device_path = devices.empty() ? std::nullopt : std::optional(devices.front());
    const auto* device = find(model.devices, device_path);
    const auto* ip4 = find(model.ip4, path_of(active, "Ip4Config"));
    // The device's active access point; the connection's own may be stale after roaming.
    const auto* wireless = find(model.wireless, device_path);
    auto access_point =
        wireless == nullptr ? std::nullopt : path_of(*wireless, "ActiveAccessPoint");
    if (!access_point) {
        access_point = path_of(active, "SpecificObject");
    }
    const auto* point = find(model.access_points, access_point);
    const auto strength =
        point == nullptr ? std::nullopt : property_as<std::uint8_t>(*point, "Strength");
    const auto kind = kind_of(text_of(active, "Type"));
    Link link;
    link.id = id;
    link.kind = kind;
    link.name = text_of(active, "Id");
    link.device = text_if_any(device, "Interface");
    if (strength && kind == "wifi") {
        link.strength = static_cast<double>(*strength);
    }
    if (ip4 != nullptr) {
        link.addresses = addresses_of(*ip4);
        link.dns = nameservers_of(*ip4);
    }
    link.gateway = text_if_any(ip4, "Gateway");
    link.hw_address = text_if_any(device, "HwAddress");
    return link;
}

// The active connections worth showing, the primary first.
std::vector<Link> links_of(const Model& model, const std::optional<std::string>& primary) {
    std::vector<Link> links;
    for (const auto& path : paths_of(model.root, "ActiveConnections")) {
        if (!is_link(model, path)) {
            continue;
        }
        if (auto link = link_of(model, path)) {
            links.push_back(std::move(*link));
        }
    }
    std::ranges::stable_sort(links, [&](const Link& left, const Link& right) {
        return (left.id == primary) > (right.id == primary);
    });
    return links;
}

std::optional<std::string_view> band_of(std::uint32_t mhz) {
    if (mhz >= 2400 && mhz <= 2500) {
        return "2.4";
    }
    if (mhz >= 4900 && mhz <= 5900) {
        return "5";
    }
    if (mhz >= 5925 && mhz <= 7125) {
        return "6";
    }
    return std::nullopt;
}

std::optional<Network> network_of(const Properties& point, bool active,
                                  const std::set<std::string>& known) {
    const auto bytes = property_as<std::vector<unsigned char>>(point, "Ssid");
    const auto ssid = bytes ? ssid_of(*bytes) : std::nullopt;
    if (!ssid) {
        return std::nullopt;
    }
    const auto flag = [&](const char* name) {
        return property_as<std::uint32_t>(point, name).value_or(0);
    };
    Network network;
    network.ssid = *ssid;
    if (const auto strength = property_as<std::uint8_t>(point, "Strength")) {
        network.strength = static_cast<double>(*strength);
    }
    network.security = security_of(flag("Flags"), flag("WpaFlags"), flag("RsnFlags"));
    network.band = band_of(flag("Frequency"));
    network.active = active;
    network.known = known.contains(*ssid);
    return network;
}

// The networks around, one per SSID (its strongest access point), hidden ones left out; active
// first, then by strength, then by SSID.
std::vector<Network> networks_of(const Model& model) {
    std::set<std::string> active;
    for (const auto& [path, wireless] : model.wireless) {
        if (const auto point = path_of(wireless, "ActiveAccessPoint")) {
            active.insert(*point);
        }
    }
    std::set<std::string> known;
    for (const auto& [path, profile] : model.profiles) {
        if (profile.ssid) {
            known.insert(*profile.ssid);
        }
    }
    std::map<std::string, Network> by_ssid;
    for (const auto& [path, point] : model.access_points) {
        auto network = network_of(point, active.contains(path), known);
        if (!network) {
            continue;
        }
        auto [entry, added] = by_ssid.try_emplace(network->ssid, *network);
        const bool was_active = entry->second.active || network->active;
        if (!added && network->strength > entry->second.strength) {
            entry->second = *network;
        }
        entry->second.active = was_active;
    }
    std::vector<Network> list;
    list.reserve(by_ssid.size());
    for (auto& [ssid, network] : by_ssid) {
        list.push_back(std::move(network));
    }
    std::ranges::stable_sort(list, [](const Network& left, const Network& right) {
        if (left.active != right.active) {
            return left.active;
        }
        if (left.strength != right.strength) {
            return left.strength > right.strength;
        }
        return left.ssid < right.ssid;
    });
    return list;
}

// The saved profiles, by name; NetworkManager's own (loopback) left out.
std::vector<Profile> profiles_of(const Model& model) {
    std::set<std::string> active;
    for (const auto& [path, connection] : model.active) {
        if (const auto uuid = property_as<Glib::ustring>(connection, "Uuid")) {
            active.insert(std::string(*uuid));
        }
    }
    std::vector<Profile> list;
    for (const auto& [path, settings] : model.profiles) {
        if (settings.kind != "loopback") {
            list.push_back({.id = settings.uuid,
                            .name = settings.name,
                            .kind = kind_of(settings.kind),
                            .active = active.contains(settings.uuid)});
        }
    }
    std::ranges::stable_sort(list, [](const Profile& left, const Profile& right) {
        return std::tie(left.name, left.id) < std::tie(right.name, right.id);
    });
    return list;
}

// NMState.
std::string_view state_name(std::uint32_t state) {
    if (state == 10) {
        return "asleep";
    }
    if (state == 40) {
        return "connecting";
    }
    return state >= 50 && state <= 70 ? "connected" : "disconnected";
}

// NMConnectivityState.
std::string_view connectivity_name(std::uint32_t state) {
    switch (state) {
    case 1:
        return "none";
    case 2:
        return "portal";
    case 3:
        return "limited";
    case 4:
        return "full";
    default:
        return "unknown";
    }
}

bool has_wifi(const Model& model) {
    return !model.wireless.empty() || std::ranges::any_of(model.devices, [](const auto& device) {
        return property_as<std::uint32_t>(device.second, "DeviceType") == kWifiDevice;
    });
}

} // namespace

std::optional<std::string> path_of(const Properties& properties, const std::string& name) {
    const auto path = property_as<Path>(properties, name);
    if (!path || *path == "/") {
        return std::nullopt;
    }
    return std::string(*path);
}

std::vector<std::string> paths_of(const Properties& properties, const std::string& name) {
    std::vector<std::string> found;
    for (const auto& path :
         property_as<std::vector<Path>>(properties, name).value_or(std::vector<Path>{})) {
        found.emplace_back(path);
    }
    return found;
}

Wanted wanted(const Model& model, bool all_access_points) {
    Wanted found;
    for (const auto& path : paths_of(model.root, "Devices")) {
        found.devices.insert(path);
        if (number_of<std::uint32_t>(model.devices, path, "DeviceType") == kWifiDevice) {
            found.wireless.insert(path);
        }
    }
    for (const auto& path : paths_of(model.root, "ActiveConnections")) {
        found.active.insert(path);
    }
    for (const auto& [path, active] : model.active) {
        if (const auto ip4 = path_of(active, "Ip4Config")) {
            found.ip4.insert(*ip4);
        }
    }
    for (const auto& [path, wireless] : model.wireless) {
        if (all_access_points) {
            for (const auto& point : paths_of(wireless, "AccessPoints")) {
                found.access_points.insert(point);
            }
        } else if (const auto point = path_of(wireless, "ActiveAccessPoint")) {
            found.access_points.insert(*point);
        }
    }
    return found;
}

Snapshot snapshot_of(const Model& model) {
    Snapshot snapshot;
    if (!model.available) {
        return snapshot;
    }
    auto primary = path_of(model.root, "PrimaryConnection");
    if (primary && !is_link(model, *primary)) {
        primary.reset();
    }
    snapshot.available = true;
    snapshot.state = state_name(property_as<std::uint32_t>(model.root, "State").value_or(0));
    snapshot.connectivity =
        connectivity_name(property_as<std::uint32_t>(model.root, "Connectivity").value_or(0));
    snapshot.links = links_of(model, primary);
    snapshot.primary = std::move(primary);
    snapshot.has_wifi = has_wifi(model);
    snapshot.wifi_enabled = property_as<bool>(model.root, "WirelessEnabled").value_or(false);
    snapshot.networks = networks_of(model);
    snapshot.connections = profiles_of(model);
    return snapshot;
}

std::optional<std::string> ssid_of(std::span<const unsigned char> bytes) {
    if (std::ranges::all_of(bytes, [](unsigned char byte) { return byte == 0; })) {
        return std::nullopt;
    }
    return std::string(bytes.begin(), bytes.end());
}

std::string_view security_of(std::uint32_t flags, std::uint32_t wpa, std::uint32_t rsn) {
    const auto keys = wpa | rsn;
    if ((keys & (kKey8021x | kKeyEapSuiteB)) != 0) {
        return "enterprise";
    }
    if ((rsn & kKeySae) != 0) {
        return "wpa3";
    }
    if ((keys & kKeyPsk) != 0) {
        return "wpa2";
    }
    return keys == 0 && (flags & kPrivacy) != 0 ? "wep" : "open";
}

std::string_view kind_of(std::string_view nm_type) {
    if (nm_type == "802-11-wireless") {
        return "wifi";
    }
    if (nm_type == "802-3-ethernet") {
        return "ethernet";
    }
    return nm_type == "vpn" || nm_type == "wireguard" ? "vpn" : "other";
}

std::optional<Seen> strongest(const Model& model, std::string_view ssid) {
    std::optional<Seen> best;
    std::uint8_t best_strength = 0;
    for (const auto& [device, wireless] : model.wireless) {
        for (const auto& path : paths_of(wireless, "AccessPoints")) {
            const auto found = model.access_points.find(path);
            if (found == model.access_points.end()) {
                continue;
            }
            const auto& point = found->second;
            const auto bytes = property_as<std::vector<unsigned char>>(point, "Ssid");
            if ((bytes ? ssid_of(*bytes) : std::nullopt) != ssid) {
                continue;
            }
            const auto strength = property_as<std::uint8_t>(point, "Strength").value_or(0);
            if (best && strength <= best_strength) {
                continue;
            }
            const auto flag = [&](const char* name) {
                return property_as<std::uint32_t>(point, name).value_or(0);
            };
            best = Seen{.device = device,
                        .access_point = path,
                        .security = security_of(flag("Flags"), flag("WpaFlags"), flag("RsnFlags"))};
            best_strength = strength;
        }
    }
    return best;
}

std::optional<Settings> settings_of(const AllSettings& all) {
    const auto connection = all.find("connection");
    if (connection == all.end()) {
        return std::nullopt;
    }
    const auto uuid = property_as<Glib::ustring>(connection->second, "uuid");
    const auto kind = property_as<Glib::ustring>(connection->second, "type");
    if (!uuid || !kind) {
        return std::nullopt;
    }
    Settings settings;
    settings.uuid = *uuid;
    settings.name = text_of(connection->second, "id");
    settings.kind = *kind;
    if (const auto wireless = all.find("802-11-wireless"); wireless != all.end()) {
        if (const auto bytes = property_as<std::vector<unsigned char>>(wireless->second, "ssid")) {
            settings.ssid = ssid_of(*bytes);
        }
    }
    return settings;
}

std::expected<AllSettings, std::string> new_wifi(std::string_view ssid, std::string_view security,
                                                 const std::optional<std::string>& password) {
    const auto text = [](std::string_view value) {
        return Glib::Variant<Glib::ustring>::create(Glib::ustring(std::string(value)));
    };
    const std::vector<unsigned char> bytes(ssid.begin(), ssid.end());
    AllSettings all;
    all["802-11-wireless"] = {{"ssid", Glib::Variant<std::vector<unsigned char>>::create(bytes)}};
    if (security == "open") {
        return all;
    }
    std::string_view key_management;
    if (security == "wpa2") {
        key_management = "wpa-psk";
    } else if (security == "wpa3") {
        key_management = "sae";
    } else {
        return std::unexpected("needs the connection editor");
    }
    if (!password || password->empty()) {
        return std::unexpected("needs a password");
    }
    all["802-11-wireless-security"] = {{"key-mgmt", text(key_management)},
                                       {"psk", text(*password)}};
    return all;
}

} // namespace lunebar::services::network
