#include "media_fake.hpp"

#include "lunebar/services/media/current.hpp"
#include "lunebar/services/media/service.hpp"

#include "fake_fields.hpp"

#include <array>

namespace lunebar::app {

using contract::Value;
using namespace services::media;

namespace {

constexpr std::array<std::string_view, 3> kStatuses{"playing", "paused", "stopped"};
constexpr std::array<std::string_view, 3> kRepeats{"none", "track", "playlist"};

Can can_of(const Value& value) {
    const auto flag = [&](std::string_view key) { return value.get(key).as_bool().value_or(true); };
    return {.play = flag("play"),
            .pause = flag("pause"),
            .next = flag("next"),
            .previous = flag("previous"),
            .seek = flag("seek"),
            .raise = flag("raise")};
}

Player player_of(const Value& value, core::Clock::time_point now) {
    Player player;
    player.id = text(value, "id").value_or("");
    player.name = text(value, "name").value_or(player.id);
    player.app_id = text(value, "app_id");
    player.status = known(value.get("status"), kStatuses, "stopped");
    player.title = text(value, "title");
    player.artist = text(value, "artist");
    player.album = text(value, "album");
    player.art_url = text(value, "art_url");
    player.length = value.get("length").as_f64();
    player.volume = value.get("volume").as_f64();
    player.shuffle = value.get("shuffle").as_bool();
    if (text(value, "repeat")) {
        player.repeat = known(value.get("repeat"), kRepeats, "none");
    }
    player.rate = value.get("rate").as_f64().value_or(1.0);
    player.can = can_of(value.get("can"));
    if (const auto seconds = value.get("position").as_f64()) {
        player.position = Position{.seconds = *seconds, .at = now};
    }
    return player;
}

} // namespace

Snapshot media_snapshot_of(const Value& value, core::Clock::time_point now) {
    Snapshot snapshot;
    snapshot.available = value.get("available").as_bool().value_or(true);
    for (const auto& player : value.get("players").items()) {
        snapshot.players.push_back(player_of(player, now));
    }
    snapshot.current = text(value, "current");
    if (!snapshot.current) {
        snapshot.current = Current().pick(snapshot.players);
    }
    return snapshot;
}

void MediaFake::set(const Value& snapshot) {
    fake_->set(media_snapshot_of(snapshot, scheduler_.now()));
    if (!std::exchange(installed_, true)) {
        registry_.typed<MediaService>("media")->use_backend(fake_);
    }
}

bool MediaFake::set_on_follow(const Value& snapshot) {
    fake_->set_on_follow(media_snapshot_of(snapshot, scheduler_.now()));
    return true;
}

Value MediaFake::take_requests() {
    contract::ValueArray requests;
    for (const auto& request : fake_->take_requests()) {
        requests.emplace_back(describe(request));
    }
    return Value::array(std::move(requests));
}

Value MediaFake::following() {
    const auto& follow = fake_->following();
    return Value::object(
        {{"players", Value(follow.players)}, {"position", Value(follow.position)}});
}

} // namespace lunebar::app
