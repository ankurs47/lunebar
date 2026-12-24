#include "lunebar/services/network/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/network_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;

namespace {

Value snapshot_value() {
    return Value::object(
        {{"state", Value("connecting")},
         {"primary", Value("/AC/1")},
         {"links",
          Value::array({Value::object({{"id", Value("/AC/1")},
                                       {"kind", Value("wifi")},
                                       {"name", Value("Home")},
                                       {"addresses", Value::array({Value("10.0.0.2/24")})}})})},
         {"networks", Value::array({Value::object({{"ssid", Value("Home")},
                                                   {"security", Value("wpa3")},
                                                   {"band", Value("2.4")},
                                                   {"known", Value(true)}}),
                                    Value::object({{"ssid", Value("Odd")},
                                                   {"security", Value("made-up")},
                                                   {"band", Value("60")}})})}});
}

} // namespace

TEST_CASE("a test's plain object is a network snapshot", "[main][fakes]") {
    const auto snapshot = app::network_snapshot_of(snapshot_value());
    CHECK(snapshot.available);
    CHECK(snapshot.state == "connecting");
    CHECK(snapshot.connectivity == "full");
    CHECK(snapshot.primary == "/AC/1");
    REQUIRE(snapshot.links.size() == 1);
    CHECK(snapshot.links[0].addresses == std::vector<std::string>{"10.0.0.2/24"});
    REQUIRE(snapshot.networks.size() == 2);
    CHECK(snapshot.networks[0].security == "wpa3");
    CHECK(snapshot.networks[0].band == "2.4");
    CHECK(snapshot.networks[0].known);
    // Text outside the known words falls back, so the snapshot only ever holds the known ones.
    CHECK(snapshot.networks[1].security == "open");
    CHECK(snapshot.networks[1].band == "5");
    CHECK_FALSE(snapshot.networks[1].known);
}

TEST_CASE("the first snapshot of the network fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    registry.add({.name = "network",
                  .options = {},
                  .check = nullptr,
                  .lingers = true,
                  .make = [&] -> std::shared_ptr<services::Service> {
                      return services::network::NetworkService::make(
                          scheduler, std::make_shared<services::network::FakeBackend>());
                  }});
    app::NetworkFake fake(registry);
    const auto service = registry.get("network");
    fake.set(snapshot_value());
    CHECK(service->published()->values().get("state") == Value("connecting"));
    service->write(std::nullopt, Value(), "wifi_enabled", Value(false));
    scheduler.run_until_idle();
    CHECK(fake.take_requests() == Value::array({Value("SetWifi(false)")}));
    const auto lease = service->feeds()->acquire("rates");
    // The write kept `state` running for a linger period.
    CHECK(fake.following() ==
          Value::object(
              {{"state", Value(true)}, {"networks", Value(false)}, {"rates", Value(true)}}));
}
