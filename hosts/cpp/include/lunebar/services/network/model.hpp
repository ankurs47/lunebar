#pragma once

#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/services/network/snapshot.hpp"

#include <glibmm/variant.h>

#include <expected>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>

namespace lunebar::services::network {

using Properties = platform::dbus::Properties;

/// A saved profile's settings that matter here (from `GetSettings`).
struct Settings {
    std::string uuid;
    std::string name;
    /// NetworkManager's type, such as `802-11-wireless`.
    std::string kind;
    std::optional<std::string> ssid;

    [[nodiscard]] bool operator==(const Settings&) const = default;
};

/// NetworkManager's objects as GIO cached their properties, by D-Bus path. The functions below
/// read it, so the D-Bus side only fills the model.
struct Model {
    bool available = false;
    Properties root;
    std::map<std::string, Properties> devices;
    /// The `Device.Wireless` properties of the Wi-Fi devices, by the device's path.
    std::map<std::string, Properties> wireless;
    std::map<std::string, Properties> active;
    std::map<std::string, Properties> ip4;
    std::map<std::string, Properties> access_points;
    /// By the profile's path.
    std::map<std::string, Settings> profiles;
};

/// The objects to follow, by path.
struct Wanted {
    std::set<std::string> devices;
    std::set<std::string> wireless;
    std::set<std::string> active;
    std::set<std::string> ip4;
    std::set<std::string> access_points;

    [[nodiscard]] bool operator==(const Wanted&) const = default;
};

/// What the model names: the devices and active connections, the Wi-Fi devices' interfaces, the
/// active connections' IPv4 configs, and access points: every one with `all_access_points` (the
/// networks feed), else only the active ones (for the signal).
[[nodiscard]] Wanted wanted(const Model& model, bool all_access_points);

/// The snapshot the model makes, without the rates.
[[nodiscard]] Snapshot snapshot_of(const Model& model);

/// An SSID as text; none for a hidden network (empty, or all zero bytes).
[[nodiscard]] std::optional<std::string> ssid_of(std::span<const unsigned char> bytes);

/// A network's security from its access point's flags. A WPA2/WPA3 transition network is WPA3;
/// Enhanced Open (OWE) needs no password, so it's open.
[[nodiscard]] std::string_view security_of(std::uint32_t flags, std::uint32_t wpa,
                                           std::uint32_t rsn);

/// A connection type in the service's words.
[[nodiscard]] std::string_view kind_of(std::string_view nm_type);

/// An object path property; none for NetworkManager's "none", `/`.
[[nodiscard]] std::optional<std::string> path_of(const Properties& properties,
                                                 const std::string& name);
/// An object path list property.
[[nodiscard]] std::vector<std::string> paths_of(const Properties& properties,
                                                const std::string& name);

/// A profile's settings by setting name (`GetSettings`' `a{sa{sv}}`).
using AllSettings = std::map<std::string, Properties>;

/// The settings that matter from a profile's `GetSettings` reply.
[[nodiscard]] std::optional<Settings> settings_of(const AllSettings& all);

/// A new Wi-Fi profile's settings for `AddAndActivateConnection`: NetworkManager fills in the
/// rest. Enterprise and WEP networks need more than a password, so the editor.
[[nodiscard]] std::expected<AllSettings, std::string>
new_wifi(std::string_view ssid, std::string_view security,
         const std::optional<std::string>& password);

/// Where a join of a network goes: a Wi-Fi device that sees it, and the access point there.
struct Seen {
    std::string device;
    std::string access_point;
    std::string_view security = "open";

    [[nodiscard]] bool operator==(const Seen&) const = default;
};

/// The strongest access point of `ssid` among those a Wi-Fi device lists as its own, and the
/// network's security, where the model has them.
[[nodiscard]] std::optional<Seen> strongest(const Model& model, std::string_view ssid);

} // namespace lunebar::services::network
