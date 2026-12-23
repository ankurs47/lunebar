#include "lunebar/services/tray/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/tray_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;

namespace {

Value snapshot_value() {
    return Value::object(
        {{"items",
          Value::array({Value::object({{"id", Value("a/x")},
                                       {"status", Value("sideways")},
                                       {"has_menu", Value(true)}}),
                        Value::object({{"id", Value("b/x")}, {"activates", Value(false)}})})},
         {"menus",
          Value::object({{"a/x", Value::array({Value::object(
                                     {{"id", Value(std::int64_t{3})},
                                      {"label", Value("More")},
                                      {"toggle", Value("radio")},
                                      {"children", Value::array({Value::object({})})}})})}})}});
}

} // namespace

TEST_CASE("a test's plain object is a tray snapshot", "[main][fakes]") {
    const auto snapshot = app::tray_snapshot_of(snapshot_value());
    CHECK(snapshot.available);
    REQUIRE(snapshot.items.size() == 2);
    CHECK(snapshot.items[0].id == "a/x");
    // Text outside the known words falls back, so the snapshot only ever holds the known ones.
    CHECK(snapshot.items[0].status == "active");
    CHECK(snapshot.items[0].has_menu);
}

TEST_CASE("the first snapshot of the tray fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    registry.add({.name = "tray",
                  .options = {},
                  .check = nullptr,
                  .lingers = true,
                  .make = [&] -> std::shared_ptr<services::Service> {
                      return services::tray::TrayService::make(
                          scheduler, std::make_shared<services::tray::FakeBackend>());
                  }});
    app::TrayFake fake(registry);
    const auto service = registry.get("tray");
    fake.set(snapshot_value());
    CHECK(service->published()->values().get("items").items().size() == 2);
    (void)service->call("secondary_activate_item", std::vector{Value("a/x")});
    scheduler.run_until_idle();
    CHECK(fake.take_requests() == Value::array({Value("SecondaryActivate(\"a/x\")")}));
    CHECK(fake.following() == Value(true));
}
