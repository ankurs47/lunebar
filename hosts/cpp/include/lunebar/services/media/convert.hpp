#pragma once

#include "lunebar/platform/dbus/variant.hpp"
#include "lunebar/services/media/snapshot.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace lunebar::services::media {

inline constexpr std::string_view kBusPrefix = "org.mpris.MediaPlayer2.";

/// The player on bus name `id` from the properties of its root (`org.mpris.MediaPlayer2`) and
/// player interfaces: the status and loop mode named, microseconds as seconds, volume as a
/// percentage, and what players leave out or fill wrongly (an empty title, an artist that's a
/// string, a zero length) as none.
[[nodiscard]] Player player_of(std::string_view id, const platform::dbus::Json& root,
                               const platform::dbus::Json& player);

/// `spotify` for `org.mpris.MediaPlayer2.spotify`, `vlc` for `...vlc.instance123`.
[[nodiscard]] std::string short_name(std::string_view id);

/// A player's `Position` (microseconds) in seconds; none if it isn't a time or is negative.
[[nodiscard]] std::optional<double> position_seconds(const platform::dbus::Json& micros);

/// The `LoopStatus` MPRIS takes for a name `repeat` gives.
[[nodiscard]] std::string_view loop_status(std::string_view repeat);

} // namespace lunebar::services::media
