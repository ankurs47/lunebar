#include "values.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace lunebar::services::media {

using contract::Value;
using contract::ValueArray;

namespace {

Value text(const std::optional<std::string>& value) {
    return value ? Value(*value) : Value();
}

Value number(const std::optional<double>& value) {
    return value ? Value(*value) : Value();
}

Value player_value(const Player& player) {
    const auto& can = player.can;
    return Value::object({{"id", Value(player.id)},
                          {"name", Value(player.name)},
                          {"app_id", text(player.app_id)},
                          {"status", Value(std::string(player.status))},
                          {"title", text(player.title)},
                          {"artist", text(player.artist)},
                          {"album", text(player.album)},
                          {"art_url", text(player.art_url)},
                          {"length", number(player.length)},
                          {"volume", number(player.volume)},
                          {"shuffle", player.shuffle ? Value(*player.shuffle) : Value()},
                          {"repeat", player.repeat ? Value(std::string(*player.repeat)) : Value()},
                          {"rate", Value(player.rate)},
                          {"can", Value::object({{"play", Value(can.play)},
                                                 {"pause", Value(can.pause)},
                                                 {"next", Value(can.next)},
                                                 {"previous", Value(can.previous)},
                                                 {"seek", Value(can.seek)},
                                                 {"raise", Value(can.raise)}})}});
}

} // namespace

const Player* current_player(const Snapshot& snapshot) {
    if (!snapshot.current) {
        return nullptr;
    }
    const auto found = std::ranges::find(snapshot.players, *snapshot.current, &Player::id);
    return found == snapshot.players.end() ? nullptr : &*found;
}

std::optional<double> position_of(const Snapshot& snapshot, core::Clock::time_point now) {
    const auto* const player = current_player(snapshot);
    if (player == nullptr || !player->position) {
        return std::nullopt;
    }
    const auto& read = *player->position;
    const auto elapsed =
        std::chrono::duration<double>(std::max(now - read.at, core::Clock::duration::zero()));
    const double moved = player->status == "playing" ? elapsed.count() * player->rate : 0.0;
    double seconds = read.seconds + moved;
    if (player->length) {
        seconds = std::min(seconds, *player->length);
    }
    return std::round(seconds * 10.0) / 10.0;
}

std::vector<Value> values_of(const Snapshot& snapshot, core::Clock::time_point now) {
    ValueArray players;
    for (const auto& player : snapshot.players) {
        players.push_back(player_value(player));
    }
    return {Value(snapshot.available), Value::array(std::move(players)),
            snapshot.current ? Value(*snapshot.current) : Value(),
            number(position_of(snapshot, now))};
}

} // namespace lunebar::services::media
