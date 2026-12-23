#include "lunebar/services/power/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/power_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;

TEST_CASE("a test's plain object is a power snapshot", "[main][fakes]") {
    const auto snapshot = app::power_snapshot_of(
        Value::object({{"profile", Value("balanced")},
                       {"profiles", Value::array({Value("balanced"), Value("performance")})},
                       {"can", Value::object({{"hibernate", Value(false)}})}}));
    CHECK(snapshot.logind); // there unless said otherwise
    CHECK(snapshot.profile == "balanced");
    CHECK(snapshot.profiles.size() == 2);
    CHECK(snapshot.can.suspend);
    CHECK_FALSE(snapshot.can.hibernate);
    CHECK_FALSE(snapshot.stay_awake);
}

TEST_CASE("the first snapshot of the power fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    registry.add({.name = "power",
                  .options = {},
                  .check = [](std::string_view, const Value&) -> std::expected<void, std::string> {
                      return std::unexpected("not an option");
                  },
                  .lingers = true,
                  .make = [&] -> std::shared_ptr<services::Service> {
                      return services::power::PowerService::make(
                          scheduler, std::make_shared<services::power::FakeBackend>());
                  }});
    app::PowerFake fake(registry);
    const auto service = registry.get("power");
    fake.set(Value::object({{"profile", Value("balanced")}}));
    CHECK(service->published()->values().get("profile") == Value("balanced"));
    service->write(std::nullopt, Value(), "stay_awake", Value(true));
    CHECK(fake.take_requests() == Value::array({Value("stay_awake on")}));
    const auto lease = service->feeds()->acquire("power");
    CHECK(fake.following() == Value(true));
}
