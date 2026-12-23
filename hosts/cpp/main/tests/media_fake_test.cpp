#include "lunebar/services/media/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/media_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;

namespace {

Value snapshot_value() {
    return Value::object(
        {{"players",
          Value::array({Value::object({{"id", Value("a")},
                                       {"status", Value("paused")},
                                       {"repeat", Value("sideways")},
                                       {"position", Value(12.0)},
                                       {"can", Value::object({{"next", Value(false)}})}}),
                        Value::object({{"id", Value("b")}, {"status", Value("playing")}})})}});
}

} // namespace

TEST_CASE("a test's plain object is a media snapshot", "[main][fakes]") {
    const core::Clock::time_point now{};
    const auto snapshot = app::media_snapshot_of(snapshot_value(), now);
    CHECK(snapshot.available);
    REQUIRE(snapshot.players.size() == 2);
    CHECK(snapshot.players[0].name == "a");
    CHECK(snapshot.players[0].status == "paused");
    // Text outside the known words falls back, so the snapshot only ever holds the known ones.
    CHECK(snapshot.players[0].repeat == "none");
    CHECK(snapshot.players[0].position == services::media::Position{.seconds = 12.0, .at = now});
    CHECK_FALSE(snapshot.players[0].can.next);
    CHECK(snapshot.players[0].can.play);
    // Without `current`, the one the service would pick.
    CHECK(snapshot.current == "b");
}

TEST_CASE("the first snapshot of the media fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    registry.add({.name = "media",
                  .options = {},
                  .check = nullptr,
                  .lingers = true,
                  .make = [&] -> std::shared_ptr<services::Service> {
                      return services::media::MediaService::make(
                          scheduler, std::make_shared<services::media::FakeBackend>(scheduler));
                  }});
    app::MediaFake fake(registry, scheduler);
    const auto service = registry.get("media");
    fake.set(snapshot_value());
    CHECK(service->published()->values().get("player") == Value("b"));
    (void)service->call("pause", {});
    CHECK(fake.take_requests() == Value::array({Value("Command(\"b\", Pause)")}));
    CHECK(fake.following() ==
          Value::object({{"players", Value(true)}, {"position", Value(false)}}));
}
