#include "lunebar/services/sensors/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/sensors_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;

namespace {

Value snapshot_value() {
    return Value::object(
        {{"readings", Value::array({Value::object({{"id", Value("k10temp/temp1")},
                                                   {"chip", Value("k10temp")},
                                                   {"label", Value("Tctl")},
                                                   {"kind", Value("fan")},
                                                   {"value", Value(52.0)},
                                                   {"critical", Value(95.0)}})})}});
}

} // namespace

TEST_CASE("a test's plain object is a sensors snapshot", "[main][fakes]") {
    const auto snapshot = app::sensors_snapshot_of(snapshot_value());
    REQUIRE(snapshot.readings.size() == 1);
    const auto& reading = snapshot.readings[0];
    CHECK(reading.id == "k10temp/temp1");
    CHECK(reading.kind == services::sensors::Kind::Fan);
    CHECK(reading.value == 52.0);
    CHECK(reading.critical == 95.0);
    CHECK_FALSE(reading.high);
    CHECK(app::sensors_snapshot_of(Value::object({})).readings.empty());
}

TEST_CASE("the first snapshot of the sensors fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    registry.add({.name = "sensors",
                  .options = {"interval", "temperature"},
                  .check = services::sensors::SensorsService::check_option,
                  .lingers = false,
                  .make = [&] -> std::shared_ptr<services::Service> {
                      return services::sensors::SensorsService::make(
                          scheduler, std::make_shared<services::sensors::FakeBackend>());
                  }});
    app::SensorsFake fake(registry);
    const auto service = registry.get("sensors");
    fake.set(snapshot_value());
    CHECK(service->published()->values().get("available") == Value(true));
    auto lease = service->feeds()->acquire("sensors");
    CHECK(fake.following() == Value(true));
    CHECK(service->set_option("interval", Value(std::int64_t{4})));
    CHECK(fake.take_requests() == Value::array({Value(4.0)}));
}
