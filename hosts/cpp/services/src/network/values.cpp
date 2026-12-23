#include "values.hpp"

namespace lunebar::services::network {

using contract::Value;
using contract::ValueArray;

namespace {

Value text(std::string_view value) {
    return Value(std::string(value));
}

Value text(const std::optional<std::string>& value) {
    return value ? Value(*value) : Value();
}

Value number(const std::optional<double>& value) {
    return value ? Value(*value) : Value();
}

Value strings(const std::vector<std::string>& values) {
    ValueArray items;
    for (const auto& each : values) {
        items.emplace_back(each);
    }
    return Value::array(std::move(items));
}

Value link_value(const Link& link) {
    return Value::object({{"id", Value(link.id)},
                          {"kind", text(link.kind)},
                          {"name", Value(link.name)},
                          {"device", text(link.device)},
                          {"strength", number(link.strength)},
                          {"addresses", strings(link.addresses)},
                          {"gateway", text(link.gateway)},
                          {"dns", strings(link.dns)},
                          {"hw_address", text(link.hw_address)}});
}

Value network_value(const Network& network) {
    return Value::object({{"id", Value(network.ssid)},
                          {"ssid", Value(network.ssid)},
                          {"strength", number(network.strength)},
                          {"security", text(network.security)},
                          {"band", network.band ? text(*network.band) : Value()},
                          {"active", Value(network.active)},
                          {"known", Value(network.known)}});
}

Value profile_value(const Profile& profile) {
    return Value::object({{"id", Value(profile.id)},
                          {"name", Value(profile.name)},
                          {"kind", text(profile.kind)},
                          {"active", Value(profile.active)}});
}

template <typename Item, typename Convert>
Value list_value(const std::vector<Item>& items, Convert convert) {
    ValueArray values;
    for (const auto& item : items) {
        values.push_back(convert(item));
    }
    return Value::array(std::move(values));
}

} // namespace

std::vector<Value> values_of(const Snapshot& snapshot) {
    return {Value(snapshot.available),
            text(snapshot.state),
            text(snapshot.connectivity),
            list_value(snapshot.links, link_value),
            text(snapshot.primary),
            Value(snapshot.has_wifi),
            Value(snapshot.wifi_enabled),
            list_value(snapshot.connections, profile_value),
            list_value(snapshot.networks, network_value),
            number(snapshot.rx_rate),
            number(snapshot.tx_rate)};
}

} // namespace lunebar::services::network
