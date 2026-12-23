#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/services/media/snapshot.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace lunebar::services::media {

/// What a write changes: the current player's position, or one of a player's fields.
struct Key {
    enum class Field : unsigned char { Position, Volume, Shuffle, Repeat };

    Field field = Field::Position;
    /// For a position, the player that was current when it was written, so a seek in flight
    /// doesn't stand in for one on the player that is current after it.
    std::string player;

    /// The setter's key: `volume/<id>`.
    [[nodiscard]] std::string text() const;
    [[nodiscard]] static std::optional<Key> parse(std::string_view text);

    [[nodiscard]] bool operator==(const Key&) const = default;
};

/// The key for a write to `field`; `current` is the current player's id, if any. Throws
/// `HostError::invalid` for a field that isn't writable or a missing player.
[[nodiscard]] Key key_of(std::optional<std::string_view> list, const contract::Value& id,
                         std::string_view field, const std::optional<std::string>& current);

/// The value to send, or none when it's the wrong type. Levels are clamped and always floats, so
/// they compare equal to the published ones.
[[nodiscard]] std::optional<contract::Value> checked(const Key& key, const contract::Value& value);

/// What the field expects, for the error.
[[nodiscard]] std::string_view expected(const Key& key);

/// The value the key has now, for the setter to compare.
[[nodiscard]] contract::Value current_value(const Snapshot& snapshot, const Key& key,
                                            core::Clock::time_point now);

/// The request for a write the setter sends; none when the player or its track is gone by now.
[[nodiscard]] std::optional<Request> request_of(const Key& key, const contract::Value& value,
                                                const Snapshot& snapshot);

} // namespace lunebar::services::media
