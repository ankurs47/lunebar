#pragma once

// tzdata's tables: the principal city of each zone from `zone1970.tab`, and links between zones
// (`Asia/Calcutta` to `Asia/Kolkata`) from `tzdata.zi`.

#include <optional>
#include <string_view>

namespace lunebar::services::location {

struct Coordinates {
    double latitude = 0.0;
    double longitude = 0.0;

    [[nodiscard]] bool operator==(const Coordinates&) const = default;
};

/// `zone`'s principal city in the text of `zone1970.tab`.
[[nodiscard]] std::optional<Coordinates> coordinates(std::string_view table, std::string_view zone);

/// The zone `zone` links to in the text of `tzdata.zi` (`L Asia/Kolkata Asia/Calcutta`).
[[nodiscard]] std::optional<std::string_view> link_target(std::string_view zi,
                                                          std::string_view zone);

/// `+5230+01322` or `-332750-0702354`: the latitude, then the longitude.
[[nodiscard]] std::optional<Coordinates> iso6709(std::string_view position);

} // namespace lunebar::services::location
