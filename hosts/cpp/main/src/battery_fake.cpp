#include "battery_fake.hpp"

#include "lunebar/services/battery/service.hpp"

#include <algorithm>
#include <array>

namespace lunebar::app {

using contract::Value;
using namespace services::battery;

namespace {

constexpr std::array<std::string_view, 8> kKinds{"battery", "line_power", "mouse", "keyboard",
                                                 "headset", "headphones", "phone", "unknown"};
constexpr std::array<std::string_view, 6> kStates{"charging",     "discharging", "full",
                                                  "not_charging", "empty",       "unknown"};

// The listed name `value` says, so a device's text is always one of the known ones.
std::string_view known(const Value& value, std::span<const std::string_view> names,
                       std::string_view otherwise) {
    const auto text = value.as_str();
    const auto found = text ? std::ranges::find(names, *text) : names.end();
    return found == names.end() ? otherwise : *found;
}

std::optional<std::string> text(const Value& value, std::string_view key) {
    const auto found = value.get(key).as_str();
    return found ? std::optional(std::string(*found)) : std::nullopt;
}

Device device_of(const Value& value) {
    return {.id = text(value, "id").value_or(""),
            .kind = known(value.get("kind"), kKinds, "battery"),
            .present = value.get("present").as_bool().value_or(true),
            .name = text(value, "name"),
            .percent = value.get("percent").as_f64(),
            .state = known(value.get("state"), kStates, "unknown"),
            .time_to_empty = value.get("time_to_empty").as_f64(),
            .time_to_full = value.get("time_to_full").as_f64(),
            .rate = value.get("rate").as_f64(),
            .icon = text(value, "icon")};
}

} // namespace

Snapshot battery_snapshot_of(const Value& value) {
    Snapshot snapshot;
    snapshot.on_battery = value.get("on_battery").as_bool().value_or(false);
    if (const auto& display = value.get("display"); !display.is_null()) {
        snapshot.display = device_of(display);
    }
    for (const auto& device : value.get("devices").items()) {
        snapshot.devices.push_back(device_of(device));
    }
    return snapshot;
}

void BatteryFake::set(const Value& snapshot) {
    fake_->set(battery_snapshot_of(snapshot));
    if (!std::exchange(installed_, true)) {
        registry_.typed<BatteryService>("battery")->use_backend(fake_);
    }
}

Value BatteryFake::following() {
    return {fake_->following()};
}

} // namespace lunebar::app
