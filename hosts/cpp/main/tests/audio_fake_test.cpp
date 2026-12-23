#include "lunebar/services/audio/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/audio_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;
using namespace services::audio;

namespace {

Value snapshot_value() {
    return Value::object(
        {{"default_sink", Value("speakers")},
         {"sinks", Value::array({Value::object(
                       {{"id", Value("speakers")},
                        {"volume", Value(40.0)},
                        {"ports", Value::array({Value::object({{"id", Value("hdmi")}})})}})})},
         {"streams", Value::array({Value::object({{"id", Value(std::int64_t{5})}})})}});
}

} // namespace

TEST_CASE("a test's plain object is an audio snapshot", "[main][fakes]") {
    const auto snapshot = app::audio_snapshot_of(snapshot_value());
    CHECK(snapshot.available);
    CHECK(snapshot.default_sink == "speakers");
    REQUIRE(snapshot.sinks.size() == 1);
    CHECK(snapshot.sinks[0].name == "speakers"); // named by its id
    CHECK(snapshot.sinks[0].ports[0].available);
    CHECK(snapshot.streams[0].id == 5);
}

TEST_CASE("the first snapshot of the audio fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    registry.add({.name = "audio",
                  .options = {"max_volume"},
                  .check = AudioService::check_option,
                  .lingers = true,
                  .make = [&] -> std::shared_ptr<services::Service> {
                      return AudioService::make(scheduler, std::make_shared<FakeBackend>());
                  }});
    app::AudioFake fake(registry);
    const auto service = registry.get("audio");
    fake.set(snapshot_value());
    CHECK(service->published()->values().get("volume") == Value(40.0));
    service->write(std::nullopt, Value(), "volume", Value(std::int64_t{25}));
    scheduler.run_until_idle();
    CHECK(fake.take_requests() == Value::array({Value("Volume(Sink(\"speakers\"), 25.0)")}));
    const auto lease = service->feeds()->acquire("streams");
    // The write kept `devices` running for a linger period.
    CHECK(fake.following() == Value::object({{"devices", Value(true)}, {"streams", Value(true)}}));
}
