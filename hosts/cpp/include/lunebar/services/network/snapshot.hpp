#pragma once

#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::network {

/// An active connection.
struct Link {
    /// Its D-Bus path.
    std::string id;
    /// `wifi`, `ethernet`, `vpn` or `other`.
    std::string_view kind = "other";
    /// The profile's name (for Wi-Fi, usually the SSID).
    std::string name;
    /// Its interface, such as `wlp5s0`.
    std::optional<std::string> device;
    /// Wi-Fi only.
    std::optional<double> strength;
    /// CIDRs, such as `192.168.1.20/24`.
    std::vector<std::string> addresses;
    std::optional<std::string> gateway;
    std::vector<std::string> dns;
    std::optional<std::string> hw_address;

    [[nodiscard]] bool operator==(const Link&) const = default;
};

/// A Wi-Fi network around: the strongest access point of an SSID.
struct Network {
    std::string ssid;
    std::optional<double> strength;
    /// `open`, `wep`, `wpa2`, `wpa3` or `enterprise`.
    std::string_view security = "open";
    /// `2.4`, `5` or `6` (GHz).
    std::optional<std::string_view> band;
    bool active = false;
    /// A saved profile has its SSID.
    bool known = false;

    [[nodiscard]] bool operator==(const Network&) const = default;
};

/// A saved connection profile.
struct Profile {
    /// Its UUID.
    std::string id;
    std::string name;
    /// As for links: `wifi`, `ethernet`, `vpn`, `other`.
    std::string_view kind = "other";
    bool active = false;

    [[nodiscard]] bool operator==(const Profile&) const = default;
};

/// What the connection manager last told the backend. Kept while stopped.
struct Snapshot {
    bool available = false;
    /// `connected`, `connecting`, `disconnected` or `asleep`.
    std::string_view state = "disconnected";
    /// `full`, `limited`, `portal`, `none` or `unknown`.
    std::string_view connectivity = "unknown";
    /// The link carrying the default route, by id.
    std::optional<std::string> primary;
    /// Primary first.
    std::vector<Link> links;
    bool has_wifi = false;
    bool wifi_enabled = false;
    /// Active first, then by strength.
    std::vector<Network> networks;
    /// By name.
    std::vector<Profile> connections;
    /// The primary link's bytes per second; none until counted.
    std::optional<double> rx_rate;
    std::optional<double> tx_rate;

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

/// What the backend follows: the connection state, the Wi-Fi networks (scanning), the rates.
struct Follow {
    bool state = false;
    bool networks = false;
    bool rates = false;

    [[nodiscard]] bool any() const noexcept { return state || networks || rates; }
    [[nodiscard]] bool operator==(const Follow&) const = default;
};

struct Request {
    enum class Type : unsigned char {
        SetWifi,
        /// Ends when the results are in.
        Scan,
        /// A known or open network, or a secured one with its password.
        Join,
        /// Deletes a network's saved profiles, by SSID.
        Forget,
        /// A link, by id.
        Deactivate,
        /// A profile, by UUID.
        Activate,
        DeactivateProfile,
    };

    Type type = Type::Scan;
    bool on = false;
    /// The SSID, link id or UUID the request names.
    std::string target;
    std::optional<std::string> password;

    [[nodiscard]] static Request set_wifi(bool on) {
        auto request = of(Type::SetWifi, {});
        request.on = on;
        return request;
    }
    [[nodiscard]] static Request scan() { return of(Type::Scan, {}); }
    [[nodiscard]] static Request join(std::string ssid, std::optional<std::string> password) {
        auto request = of(Type::Join, std::move(ssid));
        request.password = std::move(password);
        return request;
    }
    [[nodiscard]] static Request forget(std::string ssid) {
        return of(Type::Forget, std::move(ssid));
    }
    [[nodiscard]] static Request deactivate(std::string link) {
        return of(Type::Deactivate, std::move(link));
    }
    [[nodiscard]] static Request activate(std::string uuid) {
        return of(Type::Activate, std::move(uuid));
    }
    [[nodiscard]] static Request deactivate_profile(std::string uuid) {
        return of(Type::DeactivateProfile, std::move(uuid));
    }

    [[nodiscard]] bool operator==(const Request&) const = default;

private:
    [[nodiscard]] static Request of(Type type, std::string target) {
        Request request;
        request.type = type;
        request.target = std::move(target);
        return request;
    }
};

/// A request as text, for logs and for tests: `Join { ssid: "Cafe", password: None }`.
[[nodiscard]] std::string describe(const Request& request);

/// Connects and follows what its `Follow` says; disconnects when it says nothing.
class Backend : public Source<Snapshot, Follow> {
public:
    /// Sends `request`; the write ends once it has happened, or fails with a reason a person can
    /// read.
    [[nodiscard]] virtual Write send(Request request) = 0;
};

/// A backend for tests and `lunebar --test`: the test sets the snapshot and reads back what was
/// followed and asked. Requests are applied to the snapshot as the manager would confirm them;
/// joining a secured network that isn't saved, without a password, fails as it would.
class FakeBackend final : public FakeSource<Backend, Snapshot, Follow, Request> {
public:
    Write send(Request request) override;
};

} // namespace lunebar::services::network
