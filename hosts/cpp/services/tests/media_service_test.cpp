#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/media/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::media;
using namespace std::chrono_literals;
using contract::HostError;
using contract::Value;

namespace {

Player player(const std::string& id, std::string_view status) {
    Player found;
    found.id = id;
    found.name = id;
    found.status = status;
    found.title = id + " song";
    return found;
}

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>(scheduler);
    std::shared_ptr<MediaService> service = MediaService::make(scheduler, fake);

    Faked() {
        service->feeds()->set_linger(0ms);
        set(30.0);
    }

    // `a` plays at 30 s of a 200 s track, read now; `b` is paused.
    void set(double position) {
        auto playing = player("a", "playing");
        playing.length = 200.0;
        playing.volume = 40.0;
        playing.shuffle = false;
        playing.position = Position{.seconds = position, .at = scheduler.now()};
        fake->set({.available = true, .players = {playing, player("b", "paused")}, .current = "a"});
    }

    [[nodiscard]] Value value(std::string_view field) const {
        return service->published()->values().get(field);
    }
};

} // namespace

TEST_CASE("players and the current one are published", "[services][media]") {
    Faked f;
    CHECK(f.value("player") == Value("a"));
    const auto published = f.value("players");
    const auto players = published.items();
    REQUIRE(players.size() == 2);
    CHECK(players[0].get("status") == Value("playing"));
    CHECK(players[0].get("artist") == Value());
    CHECK(players[0].get("length") == Value(200.0));
}

TEST_CASE("the players feed is held and the position feed follows its readers",
          "[services][media]") {
    Faked f;
    CHECK(f.fake->following() == Follow{.players = true, .position = false});
    auto lease = f.service->feeds()->acquire("position");
    CHECK(f.fake->following() == Follow{.players = true, .position = true});
    lease.reset();
    CHECK_FALSE(f.fake->following().position);
}

TEST_CASE("the position counts on from the reading while playing", "[services][media]") {
    Faked f;
    f.scheduler.advance(4s);
    f.fake->update([](Snapshot&) {});
    CHECK(f.value("position") == Value(34.0));
}

TEST_CASE("commands go to the current player or the one named", "[services][media]") {
    Faked f;
    (void)f.service->call("pause", {});
    const std::vector<Value> next_b{Value("b")};
    (void)f.service->call("next_player", next_b);
    const std::vector<Request> expected = {Request::command_for("a", Command::Pause),
                                           Request::command_for("b", Command::Next)};
    CHECK(f.fake->take_requests() == expected);
    CHECK_THROWS_AS(f.service->call("play_player", {}), HostError);
    CHECK_THROWS_AS(f.service->call("nope", {}), HostError);
    f.fake->set({});
    CHECK_THROWS_AS(f.service->call("play", {}), HostError);
}

TEST_CASE("writes are checked and reach the player", "[services][media]") {
    Faked f;
    f.service->write("players", Value("a"), "volume", Value(70.0));
    f.service->write("players", Value("a"), "repeat", Value("track"));
    f.service->write(std::nullopt, Value(), "position", Value(90.0));
    f.scheduler.run_until_idle();
    const std::vector<Request> expected = {Request::volume("a", 70.0),
                                           Request::repeat_mode("a", "track"),
                                           Request::position("a", 90.0)};
    CHECK(f.fake->take_requests() == expected);
    CHECK_THROWS_AS(f.service->write("players", Value("a"), "repeat", Value("twice")), HostError);
    CHECK_THROWS_AS(f.service->write("players", Value("a"), "title", Value("x")), HostError);
}

TEST_CASE("a tick is due on the next whole second and never at the end of the track",
          "[services][media]") {
    Faked f;
    CHECK_FALSE(f.service->next_tick()); // positions aren't followed
    const auto lease = f.service->feeds()->acquire("position");
    CHECK(f.service->next_tick() == 1000ms);
    auto ended = f.fake->snapshot();
    ended.players[0].length = 30.0;
    f.fake->set(ended);
    CHECK_FALSE(f.service->next_tick()); // nothing to count on to
    auto paused = f.fake->snapshot();
    paused.players[0].length = 200.0;
    paused.players[0].status = "paused";
    f.fake->set(paused);
    CHECK_FALSE(f.service->next_tick()); // not playing
}

TEST_CASE("the position is republished on each whole second while read", "[services][media]") {
    Faked f;
    const auto lease = f.service->feeds()->acquire("position");
    f.set(30.0);
    CHECK(f.value("position") == Value(30.0));
    f.scheduler.advance(1s);
    CHECK(f.value("position") == Value(31.0));
    f.scheduler.advance(1s);
    CHECK(f.value("position") == Value(32.0));
}
