#include "lunebar/services/location/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/location_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;
using services::location::Origin;

TEST_CASE("a test's plain object is a location", "[main][fakes]") {
    const auto fix = app::location_snapshot_of(Value::object({{"latitude", Value(48.1)},
                                                              {"longitude", Value(11.6)},
                                                              {"accuracy", Value(3000.0)},
                                                              {"source", Value("time_zone")}}));
    REQUIRE(fix);
    CHECK(fix->latitude == 48.1);
    CHECK(fix->accuracy == 3000.0);
    CHECK(fix->origin == Origin::TimeZone);
    const auto plain = app::location_snapshot_of(
        Value::object({{"latitude", Value(1.0)}, {"longitude", Value(2.0)}}));
    CHECK(plain->origin == Origin::GeoClue);
    CHECK_FALSE(plain->accuracy);
}

TEST_CASE("no coordinates is no location", "[main][fakes]") {
    CHECK_FALSE(app::location_snapshot_of(Value()));
    CHECK_FALSE(app::location_snapshot_of(Value::object({{"latitude", Value(1.0)}})));
}

TEST_CASE("the first snapshot of the location fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    registry.add({.name = "location",
                  .options = {},
                  .check = nullptr,
                  .lingers = true,
                  .make = [&]() -> std::shared_ptr<services::Service> {
                      return services::location::LocationService::make(
                          scheduler, std::make_shared<services::location::FakeBackend>());
                  }});
    app::LocationFake fake(registry);
    const auto service = registry.get("location");
    fake.set(Value::object({{"latitude", Value(1.0)}, {"longitude", Value(2.0)}}));
    CHECK(service->published()->values().get("latitude") == Value(1.0));
    CHECK(fake.following() == Value(false));
    CHECK(fake.take_requests() == Value::array({}));
}
