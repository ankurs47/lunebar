#pragma once

#include "lunebar/platform/pulse/types.hpp"
#include "lunebar/services/audio/snapshot.hpp"

#include <optional>
#include <span>

namespace lunebar::services::audio {

/// A device or stream, with its channel volumes for setting its level later.
template <typename T> struct Converted {
    T item;
    platform::pulse::Volumes volumes;
};

/// libpulse's records as the service's devices and streams. A level is the loudest channel's
/// volume as a percentage of the normal volume, as pavucontrol shows it. A stream's `device` is
/// left for the tables to fill, since the server names it by index.
[[nodiscard]] Converted<Device> convert(const platform::pulse::Device& device);
[[nodiscard]] Converted<Stream> convert(const platform::pulse::Stream& stream);

/// `volumes` scaled so the loudest channel is at `percent`, keeping the balance.
[[nodiscard]] platform::pulse::Volumes scaled(const platform::pulse::Volumes& volumes,
                                              double percent);

/// None for a stream with no volume of its own (no channels, or invalid ones).
[[nodiscard]] std::optional<double> percent_of(const platform::pulse::Volumes& volumes);

/// Plugged if a port says so (or there are none), unknown if one can't tell.
[[nodiscard]] Plugged plugged_by(std::span<const platform::pulse::Port> ports);

/// A port's type in snake_case; none where the server doesn't know.
[[nodiscard]] std::optional<std::string> kind_name(platform::pulse::PortType type);

} // namespace lunebar::services::audio
