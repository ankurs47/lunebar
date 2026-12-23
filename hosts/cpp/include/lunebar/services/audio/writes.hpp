#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/services/audio/snapshot.hpp"

#include <optional>
#include <string_view>

namespace lunebar::services::audio {

/// What a write changes on its target.
enum class Part : unsigned char { Volume, Muted, Port };

struct WriteTarget {
    Target target;
    Part part = Part::Volume;
};

/// What a write to `field` of the item `id` in `list` (or of the service itself) changes. Throws
/// `contract::HostError` for a field that is not writable, an id that is no target, or a missing
/// default device.
[[nodiscard]] WriteTarget write_target(const Snapshot& snapshot,
                                       std::optional<std::string_view> list,
                                       const contract::Value& id, std::string_view field);

/// The stream or recording a method names by its index; throws for an id that is not one.
[[nodiscard]] Target stream_target(bool playback, const contract::Value& id, std::string_view what);

/// The value to send, or none when it is the wrong type. Levels are clamped and always floats, so
/// they compare equal to the published ones.
[[nodiscard]] std::optional<contract::Value> checked(Part part, const contract::Value& value,
                                                     double max_volume);

/// What `checked` expects, for an error message.
[[nodiscard]] std::string_view expected(Part part) noexcept;

/// The value the snapshot has now for the part of the target, for the setter to compare.
[[nodiscard]] contract::Value current(const Snapshot& snapshot, const Target& target, Part part);

} // namespace lunebar::services::audio
