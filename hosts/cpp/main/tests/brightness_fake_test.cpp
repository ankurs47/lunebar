#include "lunebar/services/brightness/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/brightness_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;

namespace {

Value snapshot_value() {
    return Value::object(
        {{"displays",
          Value::array({Value::object({{"id", Value("backlight:x")},
                                       {"name", Value("Built-in")},
                                       {"level", Value(140.0)},
                                       {"output", Value("eDP-1")}}),
                        Value::object({{"id", Value("ddc:6")}, {"kind", Value("ddc")}})})}});
}

} // namespace

TEST_CASE("a test's plain object is a brightness snapshot", "[main][fakes]") {
    const auto snapshot = app::brightness_snapshot_of(snapshot_value());
    REQUIRE(snapshot.displays.size() == 2);
    CHECK(snapshot.displays[0].level == 100); // clamped
    CHECK(snapshot.displays[0].output == "eDP-1");
    CHECK(snapshot.displays[1].kind == services::brightness::Kind::Ddc);
    CHECK_FALSE(snapshot.displays[1].level);
    CHECK(app::brightness_snapshot_of(Value::object({})).displays.empty());
}

TEST_CASE("the first snapshot of the brightness fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    registry.add({.name = "brightness",
                  .options = {"ddc", "min"},
                  .check = services::brightness::BrightnessService::check_option,
                  .lingers = true,
                  .make = [&] -> std::shared_ptr<services::Service> {
                      return services::brightness::BrightnessService::make(
                          scheduler, std::make_shared<services::brightness::FakeBackend>());
                  }});
    app::BrightnessFake fake(registry);
    const auto service = registry.get("brightness");
    fake.set(snapshot_value());
    CHECK(service->published()->values().get("level") == Value(std::int64_t{100}));
    // Installing the backend told it the `ddc` option.
    CHECK(fake.take_requests() ==
          Value::array({Value::array({Value("ddc"), Value(std::int64_t{1})})}));
    service->write(std::nullopt, Value(), "level", Value(std::int64_t{30}));
    scheduler.run_until_idle();
    CHECK(fake.take_requests() ==
          Value::array({Value::array({Value("backlight:x"), Value(std::int64_t{30})})}));
    const auto lease = service->feeds()->acquire("levels");
    CHECK(fake.following() == Value::object({{"levels", Value(true)}, {"live", Value(false)}}));
}
