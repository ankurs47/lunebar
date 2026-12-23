#pragma once

// The system time zone as a location: its IANA name, and the coordinates of its principal city
// from tzdata.

#include "lunebar/core/environment.hpp"
#include "lunebar/services/location/zones.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::services::location {

/// The local zone's IANA name: `TZ` when set (`Europe/Berlin`, `:Europe/Berlin` or a path under a
/// zoneinfo folder), else the one the link at `localtime` points to. Reads the link: blocking.
[[nodiscard]] std::optional<std::string> local_zone(const core::Environment& environment,
                                                    const std::filesystem::path& localtime);

/// tzdata's folder: `TZDIR`, else `/usr/share/zoneinfo`.
[[nodiscard]] std::filesystem::path tzdata_dir(const core::Environment& environment);

/// Where `zone`'s principal city is, from tzdata in `dir`; a link between zones is followed.
/// Blocking reads, for the pool.
[[nodiscard]] std::optional<Coordinates> city_of(const std::filesystem::path& dir,
                                                 std::string_view zone);

} // namespace lunebar::services::location
