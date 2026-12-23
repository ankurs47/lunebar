#include "lunebar/services/battery/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/battery_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;

namespace {

Value snapshot_value() {
    return Value::object({{"on_battery", Value(true)},
                          {"display", Value::object({{"kind", Value("battery")},
                                                     {"percent", Value(54.0)},
                                                     {"state", Value("discharging")}})},
                          {"devices", Value::array({Value::object({{"id", Value("/mouse")},
                                                                   {"kind", Value("not a kind")},
                                                                   {"state", Value("charging")},
                                                                   {"present", Value(false)}})})}});
}

} // namespace

TEST_CASE("a test's plain object is a battery snapshot", "[main][fakes]") {
    const auto snapshot = app::battery_snapshot_of(snapshot_value());
    CHECK(snapshot.on_battery);
    REQUIRE(snapshot.display);
    CHECK(snapshot.display->kind == "battery");
    CHECK(snapshot.display->present); // present unless said otherwise
    CHECK(snapshot.display->percent == 54.0);
    REQUIRE(snapshot.devices.size() == 1);
    CHECK(snapshot.devices[0].kind == "battery"); // an unknown kind is the default
    CHECK(snapshot.devices[0].state == "charging");
    CHECK_FALSE(snapshot.devices[0].present);
    CHECK_FALSE(app::battery_snapshot_of(Value::object({{"display", Value()}})).display);
}

TEST_CASE("the first snapshot of the battery fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    registry.add({.name = "battery",
                  .options = {},
                  .check = [](std::string_view, const Value&) -> std::expected<void, std::string> {
                      return std::unexpected("not an option");
                  },
                  .lingers = true,
                  .make = [&] -> std::shared_ptr<services::Service> {
                      return services::battery::BatteryService::make(
                          scheduler, std::make_shared<services::battery::FakeBackend>());
                  }});
    app::BatteryFake fake(registry);
    const auto service = registry.get("battery");
    fake.set(snapshot_value());
    CHECK(service->published()->values().get("available") == Value(true));
    CHECK(service->published()->values().get("percent") == Value(54.0));
    const auto lease = service->feeds()->acquire("battery");
    CHECK(fake.following() == Value(true));
}
