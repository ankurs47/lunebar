#pragma once

#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/services/battery/snapshot.hpp"

#include <optional>
#include <string_view>

namespace lunebar::services::battery {

using platform::dbus::Properties;

/// The device at `id` from its properties, UPower's numbered types and states named and its zero
/// times and rates (its "unknown") dropped; none while they are not known (UPower is not running,
/// or the device is gone).
[[nodiscard]] std::optional<Device> device_of(std::string_view id, const Properties& properties);

} // namespace lunebar::services::battery
