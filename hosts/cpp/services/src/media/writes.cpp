#include "writes.hpp"

#include "lunebar/contract/host_error.hpp"

#include "values.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace lunebar::services::media {

using contract::HostError;
using contract::Value;

namespace {

constexpr std::array<std::string_view, 3> kRepeats{"none", "track", "playlist"};
constexpr std::array<std::pair<std::string_view, Key::Field>, 4> kFields{{
    {"position", Key::Field::Position},
    {"volume", Key::Field::Volume},
    {"shuffle", Key::Field::Shuffle},
    {"repeat", Key::Field::Repeat},
}};

const Player* find(const Snapshot& snapshot, const std::string& id) {
    const auto found = std::ranges::find(snapshot.players, id, &Player::id);
    return found == snapshot.players.end() ? nullptr : &*found;
}

} // namespace

std::string Key::text() const {
    const auto* const named =
        std::ranges::find(kFields, field, &decltype(kFields)::value_type::second);
    return std::format("{}/{}", named->first, player);
}

std::optional<Key> Key::parse(std::string_view text) {
    const auto slash = text.find('/');
    const auto* const named =
        std::ranges::find(kFields, text.substr(0, slash), &decltype(kFields)::value_type::first);
    if (slash == std::string_view::npos || named == kFields.end()) {
        return std::nullopt;
    }
    return Key{.field = named->second, .player = std::string(text.substr(slash + 1))};
}

Key key_of(std::optional<std::string_view> list, const Value& id, std::string_view field,
           const std::optional<std::string>& current) {
    const auto unknown = [&] {
        return HostError::invalid(std::format("media: {} isn't writable", field));
    };
    if (!list) {
        if (field != "position") {
            throw unknown();
        }
        if (!current) {
            throw HostError::invalid("media: no player");
        }
        return {.field = Key::Field::Position, .player = *current};
    }
    const auto player = id.as_str();
    if (*list != "players" || !player) {
        throw unknown();
    }
    const auto* const named =
        std::ranges::find(kFields, field, &decltype(kFields)::value_type::first);
    if (named == kFields.end() || named->second == Key::Field::Position) {
        throw unknown();
    }
    return {.field = named->second, .player = std::string(*player)};
}

std::optional<Value> checked(const Key& key, const Value& value) {
    switch (key.field) {
    case Key::Field::Position: {
        const auto seconds = value.as_f64();
        return seconds && std::isfinite(*seconds) ? std::optional(Value(std::max(*seconds, 0.0)))
                                                  : std::nullopt;
    }
    case Key::Field::Volume: {
        const auto level = value.as_f64();
        return level && !std::isnan(*level) ? std::optional(Value(std::clamp(*level, 0.0, 100.0)))
                                            : std::nullopt;
    }
    case Key::Field::Shuffle: {
        const auto on = value.as_bool();
        return on ? std::optional(Value(*on)) : std::nullopt;
    }
    case Key::Field::Repeat: {
        const auto mode = value.as_str();
        return mode && std::ranges::contains(kRepeats, *mode) ? std::optional(Value(*mode))
                                                              : std::nullopt;
    }
    }
    return std::nullopt;
}

std::string_view expected(const Key& key) {
    switch (key.field) {
    case Key::Field::Position:
        return "seconds into the track";
    case Key::Field::Volume:
        return "a level from 0 to 100";
    case Key::Field::Shuffle:
        return "true or false";
    case Key::Field::Repeat:
        return "none, track or playlist";
    }
    return {};
}

Value current_value(const Snapshot& snapshot, const Key& key, core::Clock::time_point now) {
    const auto* const player = find(snapshot, key.player);
    switch (key.field) {
    case Key::Field::Position: {
        // Another player's position isn't counted, so a seek for it is never taken as done.
        const auto seconds =
            snapshot.current == key.player ? position_of(snapshot, now) : std::nullopt;
        return seconds ? Value(*seconds) : Value();
    }
    case Key::Field::Volume:
        return player != nullptr && player->volume ? Value(*player->volume) : Value();
    case Key::Field::Shuffle:
        return player != nullptr && player->shuffle ? Value(*player->shuffle) : Value();
    case Key::Field::Repeat:
        return player != nullptr && player->repeat ? Value(std::string(*player->repeat)) : Value();
    }
    return {};
}

std::optional<Request> request_of(const Key& key, const Value& value, const Snapshot& snapshot) {
    switch (key.field) {
    case Key::Field::Position: {
        // A seek for a player that's no longer there isn't sent to another.
        const auto seconds = value.as_f64();
        return find(snapshot, key.player) != nullptr && seconds
                   ? std::optional(Request::position(key.player, *seconds))
                   : std::nullopt;
    }
    case Key::Field::Volume: {
        const auto level = value.as_f64();
        return level ? std::optional(Request::volume(key.player, *level)) : std::nullopt;
    }
    case Key::Field::Shuffle: {
        const auto on = value.as_bool();
        return on ? std::optional(Request::shuffle(key.player, *on)) : std::nullopt;
    }
    case Key::Field::Repeat: {
        const auto mode = value.as_str();
        const auto* const found = mode ? std::ranges::find(kRepeats, *mode) : kRepeats.end();
        return found != kRepeats.end() ? std::optional(Request::repeat_mode(key.player, *found))
                                       : std::nullopt;
    }
    }
    return std::nullopt;
}

} // namespace lunebar::services::media
