#include "lunebar/services/battery/convert.hpp"

#include <array>

namespace lunebar::services::battery {

namespace {

using platform::dbus::property_as;
using platform::dbus::property_text;

// UPower's `State`. Pending charge and pending discharge are both plugged in and holding.
std::string_view state_name(std::uint32_t state) {
    switch (state) {
    case 1:
        return "charging";
    case 2:
        return "discharging";
    case 3:
        return "empty";
    case 4:
        return "full";
    case 5:
    case 6:
        return "not_charging";
    default:
        return "unknown";
    }
}

// UPower's `Type`.
std::string_view kind_name(std::uint32_t type) {
    constexpr std::array<std::string_view, 29> kinds{
        "unknown",      "line_power", "battery",  "ups",          "monitor",          "mouse",
        "keyboard",     "pda",        "phone",    "media_player", "tablet",           "computer",
        "gaming_input", "pen",        "touchpad", "modem",        "network",          "headset",
        "speakers",     "headphones", "video",    "other_audio",  "remote_control",   "printer",
        "scanner",      "camera",     "wearable", "toy",          "bluetooth_generic"};
    return type < kinds.size() ? kinds[type] : "unknown";
}

std::optional<double> seconds(const Properties& properties, const std::string& name) {
    const auto found = property_as<std::int64_t>(properties, name);
    return found && *found > 0 ? std::optional(static_cast<double>(*found)) : std::nullopt;
}

} // namespace

std::optional<Device> device_of(std::string_view id, const Properties& properties) {
    const auto type = property_as<std::uint32_t>(properties, "Type");
    if (!type) {
        return std::nullopt;
    }
    const auto state = state_name(property_as<std::uint32_t>(properties, "State").value_or(0));
    const auto rate = property_as<double>(properties, "EnergyRate").value_or(0.0);
    // A battery charging or discharging at 0 W is one whose rate UPower does not know.
    const bool moving = state == "charging" || state == "discharging";
    return Device{.id = std::string(id),
                  .kind = kind_name(*type),
                  .present = property_as<bool>(properties, "IsPresent").value_or(false),
                  .name = property_text(properties, "Model"),
                  .percent = property_as<double>(properties, "Percentage"),
                  .state = state,
                  .time_to_empty = seconds(properties, "TimeToEmpty"),
                  .time_to_full = seconds(properties, "TimeToFull"),
                  .rate = rate != 0.0 || !moving ? std::optional(rate) : std::nullopt,
                  .icon = property_text(properties, "IconName")};
}

} // namespace lunebar::services::battery
