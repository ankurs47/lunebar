#include "network_fake.hpp"

#include "lunebar/services/network/service.hpp"

#include "fake_fields.hpp"

#include <array>

namespace lunebar::app {

using contract::Value;
using namespace services::network;

namespace {

constexpr std::array<std::string_view, 4> kStates{"connected", "connecting", "disconnected",
                                                  "asleep"};
constexpr std::array<std::string_view, 5> kConnectivities{"full", "limited", "portal", "none",
                                                          "unknown"};
constexpr std::array<std::string_view, 4> kKinds{"wifi", "ethernet", "vpn", "other"};
constexpr std::array<std::string_view, 5> kSecurities{"open", "wep", "wpa2", "wpa3", "enterprise"};
constexpr std::array<std::string_view, 3> kBands{"2.4", "5", "6"};

Link link_of(const Value& value) {
    Link link;
    link.id = text(value, "id").value_or("");
    link.kind = known(value.get("kind"), kKinds, "other");
    link.name = text(value, "name").value_or("");
    link.device = text(value, "device");
    link.strength = value.get("strength").as_f64();
    link.addresses = texts(value, "addresses");
    link.gateway = text(value, "gateway");
    link.dns = texts(value, "dns");
    link.hw_address = text(value, "hw_address");
    return link;
}

Network network_of(const Value& value) {
    Network network;
    network.ssid = text(value, "ssid").value_or("");
    network.strength = value.get("strength").as_f64();
    network.security = known(value.get("security"), kSecurities, "open");
    if (!value.get("band").is_null()) {
        network.band = known(value.get("band"), kBands, "5");
    }
    network.active = value.get("active").as_bool().value_or(false);
    network.known = value.get("known").as_bool().value_or(false);
    return network;
}

Profile profile_of(const Value& value) {
    Profile profile;
    profile.id = text(value, "id").value_or("");
    profile.name = text(value, "name").value_or("");
    profile.kind = known(value.get("kind"), kKinds, "other");
    profile.active = value.get("active").as_bool().value_or(false);
    return profile;
}

} // namespace

Snapshot network_snapshot_of(const Value& value) {
    Snapshot snapshot;
    snapshot.available = value.get("available").as_bool().value_or(true);
    snapshot.state = known(value.get("state"), kStates, "connected");
    snapshot.connectivity = known(value.get("connectivity"), kConnectivities, "full");
    snapshot.primary = text(value, "primary");
    for (const auto& link : value.get("links").items()) {
        snapshot.links.push_back(link_of(link));
    }
    snapshot.has_wifi = value.get("has_wifi").as_bool().value_or(true);
    snapshot.wifi_enabled = value.get("wifi_enabled").as_bool().value_or(true);
    for (const auto& network : value.get("networks").items()) {
        snapshot.networks.push_back(network_of(network));
    }
    for (const auto& profile : value.get("connections").items()) {
        snapshot.connections.push_back(profile_of(profile));
    }
    snapshot.rx_rate = value.get("rx_rate").as_f64();
    snapshot.tx_rate = value.get("tx_rate").as_f64();
    return snapshot;
}

void NetworkFake::set(const Value& snapshot) {
    fake_->set(network_snapshot_of(snapshot));
    if (!std::exchange(installed_, true)) {
        registry_.typed<NetworkService>("network")->use_backend(fake_);
    }
}

bool NetworkFake::set_on_follow(const Value& snapshot) {
    fake_->set_on_follow(network_snapshot_of(snapshot));
    return true;
}

Value NetworkFake::take_requests() {
    contract::ValueArray requests;
    for (const auto& request : fake_->take_requests()) {
        requests.emplace_back(describe(request));
    }
    return Value::array(std::move(requests));
}

Value NetworkFake::following() {
    const auto& follow = fake_->following();
    return Value::object({{"state", Value(follow.state)},
                          {"networks", Value(follow.networks)},
                          {"rates", Value(follow.rates)}});
}

} // namespace lunebar::app
