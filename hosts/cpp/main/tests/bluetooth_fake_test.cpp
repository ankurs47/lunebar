#include "lunebar/services/bluetooth/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/bluetooth_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;

namespace {

Value snapshot_value() {
    return Value::object(
        {{"powered", Value(false)},
         {"devices",
          Value::array({Value::object({{"id", Value("AA")},
                                       {"name", Value("Pods")},
                                       {"icon", Value("audio-headset")},
                                       {"paired", Value(true)},
                                       {"battery", Value(80.0)}}),
                        Value::object({{"id", Value("BB")}, {"name", Value("Mouse")}})})}});
}

} // namespace

TEST_CASE("a test's plain object is a bluetooth snapshot", "[main][fakes]") {
    const auto snapshot = app::bluetooth_snapshot_of(snapshot_value());
    CHECK(snapshot.available);
    CHECK_FALSE(snapshot.powered);
    CHECK_FALSE(snapshot.discovering);
    REQUIRE(snapshot.devices.size() == 2);
    CHECK(snapshot.devices[0].icon == "audio-headset");
    CHECK(snapshot.devices[0].paired);
    CHECK(snapshot.devices[0].battery == 80.0);
    CHECK_FALSE(snapshot.devices[1].icon);
    CHECK_FALSE(snapshot.devices[1].battery);
}

TEST_CASE("the first snapshot of the bluetooth fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    registry.add({.name = "bluetooth",
                  .options = {},
                  .check = nullptr,
                  .lingers = true,
                  .make = [&] -> std::shared_ptr<services::Service> {
                      return services::bluetooth::BluetoothService::make(
                          scheduler, std::make_shared<services::bluetooth::FakeBackend>());
                  }});
    app::BluetoothFake fake(registry);
    const auto service = registry.get("bluetooth");
    fake.set(snapshot_value());
    CHECK(service->published()->values().get("powered") == Value(false));
    service->write(std::nullopt, Value(), "powered", Value(true));
    scheduler.run_until_idle();
    CHECK(fake.take_requests() == Value::array({Value("SetPowered(true)")}));
    const auto lease = service->feeds()->acquire("discovery");
    // The write kept `devices` running for a linger period.
    CHECK(fake.following() ==
          Value::object({{"devices", Value(true)}, {"discovery", Value(true)}}));
}
