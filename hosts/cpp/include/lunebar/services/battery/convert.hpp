#pragma once

#include "lunebar/services/battery/snapshot.hpp"

#include <giomm/dbusproxy.h>
#include <glibmm/variant.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::services::battery {

/// UPower's device properties (`org.freedesktop.UPower.Device`) by name.
using Properties = std::map<std::string, Glib::VariantBase>;

/// The device at `id` from its properties, UPower's numbered types and states named and its zero
/// times and rates (its "unknown") dropped; none while they are not known (UPower is not running,
/// or the device is gone).
[[nodiscard]] std::optional<Device> device_of(std::string_view id, const Properties& properties);

} // namespace lunebar::services::battery
