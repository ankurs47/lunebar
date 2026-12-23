#pragma once

#include "lunebar/services/source.hpp"

#include <optional>
#include <string_view>

namespace lunebar::services::location {

/// Which source answered.
enum class Origin : unsigned char { GeoClue, TimeZone };

[[nodiscard]] constexpr std::string_view name_of(Origin origin) noexcept {
    return origin == Origin::GeoClue ? "geoclue" : "time_zone";
}

/// A location: degrees, and the radius in metres it is good to, when known.
struct Fix {
    double latitude = 0.0;
    double longitude = 0.0;
    std::optional<double> accuracy;
    Origin origin = Origin::GeoClue;

    [[nodiscard]] bool operator==(const Fix&) const = default;
};

[[nodiscard]] constexpr Fix fix_of(double latitude, double longitude,
                                   std::optional<double> accuracy = std::nullopt,
                                   Origin origin = Origin::GeoClue) {
    return {.latitude = latitude, .longitude = longitude, .accuracy = accuracy, .origin = origin};
}

/// The last answer; none when no source knows. Kept while stopped.
using Snapshot = std::optional<Fix>;

/// Locates while its `Follow` holds.
using Backend = Source<Snapshot, bool>;

/// A backend for tests and `lunebar --test`.
using FakeBackend = FakeSource<Backend, Snapshot, bool>;

} // namespace lunebar::services::location
