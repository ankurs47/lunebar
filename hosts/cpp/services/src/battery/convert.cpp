#include "lunebar/services/battery/convert.hpp"

#include <array>

namespace lunebar::services::battery {

namespace {

template <typename T>
std::optional<T> value(const Properties& properties, const std::string& name) {
    const auto found = properties.find(name);
    if (found == properties.end() || !found->second ||
        !found->second.is_of_type(Glib::Variant<T>::variant_type())) {
        return std::nullopt;
    }
    return Glib::VariantBase::cast_dynamic<Glib::Variant<T>>(found->second).get();
}

// An empty text is "unknown" too.
std::optional<std::string> text(const Properties& properties, const std::string& name) {
    auto found = value<Glib::ustring>(properties, name);
    if (!found || found->empty()) {
        return std::nullopt;
    }
    return std::string(*found);
}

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
    constexpr std::array<std::string_view, 29> kKinds{
        "unknown",      "line_power", "battery",  "ups",          "monitor",          "mouse",
        "keyboard",     "pda",        "phone",    "media_player", "tablet",           "computer",
        "gaming_input", "pen",        "touchpad", "modem",        "network",          "headset",
        "speakers",     "headphones", "video",    "other_audio",  "remote_control",   "printer",
        "scanner",      "camera",     "wearable", "toy",          "bluetooth_generic"};
    return type < kKinds.size() ? kKinds[type] : "unknown";
}

std::optional<double> seconds(const Properties& properties, const std::string& name) {
    const auto found = value<std::int64_t>(properties, name);
    return found && *found > 0 ? std::optional(static_cast<double>(*found)) : std::nullopt;
}

} // namespace

std::optional<Device> device_of(std::string_view id, const Properties& properties) {
    const auto type = value<std::uint32_t>(properties, "Type");
    if (!type) {
        return std::nullopt;
    }
    const auto state = state_name(value<std::uint32_t>(properties, "State").value_or(0));
    const auto rate = value<double>(properties, "EnergyRate").value_or(0.0);
    // A battery charging or discharging at 0 W is one whose rate UPower does not know.
    const bool moving = state == "charging" || state == "discharging";
    return Device{.id = std::string(id),
                  .kind = kind_name(*type),
                  .present = value<bool>(properties, "IsPresent").value_or(false),
                  .name = text(properties, "Model"),
                  .percent = value<double>(properties, "Percentage"),
                  .state = state,
                  .time_to_empty = seconds(properties, "TimeToEmpty"),
                  .time_to_full = seconds(properties, "TimeToFull"),
                  .rate = rate != 0.0 || !moving ? std::optional(rate) : std::nullopt,
                  .icon = text(properties, "IconName")};
}

} // namespace lunebar::services::battery
