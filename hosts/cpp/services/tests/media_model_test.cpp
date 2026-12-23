#include "lunebar/services/media/convert.hpp"
#include "lunebar/services/media/current.hpp"

#include "../src/media/values.hpp"
#include "../src/media/writes.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::media;
using namespace std::chrono_literals;
using contract::Value;
using platform::dbus::Json;

namespace {

Player player(std::string id, std::string_view status) {
    Player found;
    found.id = std::move(id);
    found.status = status;
    return found;
}

Snapshot snapshot(std::string_view status, double rate, core::Clock::time_point at) {
    Player found = player("a", status);
    found.rate = rate;
    found.length = 100.0;
    found.position = Position{.seconds = 10.0, .at = at};
    return {.available = true, .players = {found}, .current = "a"};
}

} // namespace

TEST_CASE("the last to start playing is current and stays while paused", "[services][media]") {
    Current current;
    const auto both = [](std::string_view a, std::string_view b) {
        return std::vector<Player>{player("a", a), player("b", b)};
    };
    CHECK(current.pick(both("paused", "paused")) == "a");
    CHECK(current.pick(both("paused", "playing")) == "b");
    CHECK(current.pick(both("playing", "playing")) == "a"); // started last
    CHECK(current.pick(both("paused", "playing")) == "b");  // a stopped
    CHECK(current.pick(both("paused", "paused")) == "b");   // kept
}

TEST_CASE("a player that goes hands over to one playing, else the first", "[services][media]") {
    Current current;
    CHECK(current.pick({player("a", "paused"), player("b", "playing"), player("c", "paused")}) ==
          "b");
    CHECK(current.pick({player("a", "paused"), player("c", "paused")}) == "a");
    CHECK_FALSE(current.pick({}));
}

TEST_CASE("metadata and controls are plain values", "[services][media]") {
    const Json root = {{"Identity", "Spotify"}, {"CanRaise", true}};
    const Json state = {{"PlaybackStatus", "Playing"},
                        {"Metadata",
                         {{"xesam:title", "Song"},
                          {"xesam:artist", {"A", "B"}},
                          {"xesam:album", ""},
                          {"mpris:length", 225000000},
                          {"mpris:artUrl", "file:///tmp/art.png"}}},
                        {"Volume", 0.504},
                        {"LoopStatus", "Track"},
                        {"Shuffle", true},
                        {"CanPlay", true},
                        {"CanSeek", true}};
    const auto found = player_of("org.mpris.MediaPlayer2.spotify", root, state);
    CHECK(found.status == "playing");
    CHECK(found.name == "Spotify");
    CHECK(found.title == "Song");
    CHECK(found.artist == "A, B");
    CHECK_FALSE(found.album);
    CHECK(found.length == 225.0);
    CHECK(found.art_url == "file:///tmp/art.png");
    CHECK(found.volume == 50.0);
    CHECK(found.shuffle == true);
    CHECK(found.repeat == "track");
    CHECK((found.can.play && found.can.seek && found.can.raise));
    CHECK_FALSE(found.can.next);
}

TEST_CASE("a player that says little gets neutral values", "[services][media]") {
    const auto found =
        player_of("org.mpris.MediaPlayer2.vlc.instance42", Json::object(), Json::object());
    CHECK(found.name == "vlc");
    CHECK(found.status == "stopped");
    CHECK(found.rate == 1.0);
    CHECK_FALSE(found.title);
    CHECK_FALSE(found.length);
    CHECK_FALSE(found.volume);
    CHECK_FALSE(found.shuffle);
    CHECK_FALSE(found.repeat);
    CHECK(found.can == Can{});
}

TEST_CASE("odd times and levels are handled", "[services][media]") {
    const Json state = {{"Metadata", {{"mpris:length", "inf"}, {"xesam:artist", "Solo"}}},
                        {"Volume", -0.5}};
    const auto found = player_of("x", Json::object(), state);
    CHECK_FALSE(found.length);
    CHECK(found.volume == 0.0);
    CHECK(found.artist == "Solo");
    CHECK(player_of("x", Json::object(), {{"Metadata", {{"mpris:length", 0}}}}).length ==
          std::nullopt);
    CHECK_FALSE(position_seconds(Json(-5)));
    CHECK(position_seconds(Json(3500000)) == 3.5);
    CHECK(position_seconds(Json("3500000")) == 3.5);
    CHECK_FALSE(position_seconds(Json(true)));
    CHECK(loop_status("playlist") == "Playlist");
    CHECK(loop_status("whatever") == "None");
}

TEST_CASE("a playing position counts on at the rate and stops at the end", "[services][media]") {
    const core::Clock::time_point at{};
    CHECK(position_of(snapshot("playing", 1.0, at), at + 5s) == 15.0);
    CHECK(position_of(snapshot("playing", 2.0, at), at + 5s) == 20.0);
    CHECK(position_of(snapshot("playing", 1.0, at), at + 500s) == 100.0);
}

TEST_CASE("a paused position holds and an unread one is null", "[services][media]") {
    const core::Clock::time_point at{};
    CHECK(position_of(snapshot("paused", 1.0, at), at + 5s) == 10.0);
    CHECK(position_of(snapshot("stopped", 1.0, at), at + 5s) == 10.0);
    auto unread = snapshot("playing", 1.0, at);
    unread.players[0].position.reset();
    CHECK_FALSE(position_of(unread, at + 5s));
    CHECK_FALSE(position_of(Snapshot{}, at + 5s));
}

TEST_CASE("a seek keeps its player and is dropped when that player is gone", "[services][media]") {
    auto two = snapshot("paused", 1.0, {});
    two.players.push_back(player("b", "paused"));
    two.current = "b";
    const Key key{.field = Key::Field::Position, .player = "a"};
    CHECK(request_of(key, Value(10.0), two) == Request::position("a", 10.0));
    two.players.erase(two.players.begin());
    CHECK_FALSE(request_of(key, Value(10.0), two));
}

TEST_CASE("another player's position is not the current value", "[services][media]") {
    auto two = snapshot("paused", 1.0, {});
    two.players.push_back(player("b", "paused"));
    two.current = "b";
    const Key key{.field = Key::Field::Position, .player = "a"};
    CHECK(current_value(two, key, {}) == Value());
}

TEST_CASE("writes are checked and keyed", "[services][media]") {
    const Key volume{.field = Key::Field::Volume, .player = "a"};
    CHECK(checked(volume, Value(150.0)) == Value(100.0));
    CHECK_FALSE(checked(volume, Value("loud")));
    const Key repeat{.field = Key::Field::Repeat, .player = "a"};
    CHECK(checked(repeat, Value("track")));
    CHECK_FALSE(checked(repeat, Value("twice")));
    CHECK(Key::parse(volume.text()) == volume);
    CHECK_FALSE(Key::parse("nope"));
    CHECK(key_of("players", Value("a"), "shuffle", std::nullopt).field == Key::Field::Shuffle);
    CHECK_THROWS(key_of("players", Value("a"), "title", std::nullopt));
    CHECK_THROWS(key_of(std::nullopt, Value(), "position", std::nullopt));
    CHECK(key_of(std::nullopt, Value(), "position", "a").player == "a");
}
