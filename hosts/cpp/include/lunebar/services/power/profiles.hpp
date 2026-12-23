#pragma once

#include "lunebar/platform/dbus/properties.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lunebar::services::power {

/// power-profiles-daemon's properties (`org.freedesktop.UPower.PowerProfiles`) as the snapshot's
/// profile fields.
struct Profiles {
    std::optional<std::string> profile;
    /// From saver to performance.
    std::vector<std::string> profiles;
    /// Why performance is held back; none when it is not.
    std::optional<std::string> degraded;
};

/// The profile, the profiles offered and the degradation; neutral while the properties are not
/// known (the daemon is not running). Known profiles come first, from saver to performance, any
/// others after them in the daemon's order.
[[nodiscard]] Profiles profiles_of(const platform::dbus::Properties& properties);

} // namespace lunebar::services::power
