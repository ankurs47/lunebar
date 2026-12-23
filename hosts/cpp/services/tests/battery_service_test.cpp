#include "lunebar/services/battery/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::battery;
using namespace std::chrono_literals;
using contract::Value;

namespace {

Device device(std::string id, std::string_view kind, std::string name) {
    Device found;
    found.id = std::move(id);
    found.kind = kind;
    found.present = true;
    found.name = std::move(name);
    found.percent = 50.0;
    return found;
}

Snapshot snapshot() {
    auto display = device("/display", "battery", "");
    display.state = "discharging";
    display.time_to_empty = 3600.0;
    display.rate = 8.0;
    auto absent = device("/bat1", "battery", "Slot");
    absent.present = false;
    return {.on_battery = true,
            .display = display,
            .devices = {device("/ac", "line_power", "AC"), device("/mouse", "mouse", "MX"), absent,
                        device("/bat0", "battery", "Laptop"), device("/kbd", "keyboard", "K")}};
}

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>();
    std::shared_ptr<BatteryService> service = BatteryService::make(scheduler, fake);

    Faked() {
        service->feeds()->set_linger(0ms);
        fake->set(snapshot());
    }
    [[nodiscard]] Value values() const { return service->published()->values(); }
};

std::vector<std::string> ids(const Value& values) {
    std::vector<std::string> found;
    for (const auto& device : values.get("devices").items()) {
        found.emplace_back(device.get("id").as_str().value_or(""));
    }
    return found;
}

} // namespace

TEST_CASE("the display device is the battery and devices are ordered by kind",
          "[services][battery]") {
    const Faked f;
    const auto values = f.values();
    CHECK(values.get("available") == Value(true));
    CHECK(values.get("state") == Value("discharging"));
    CHECK(values.get("on_battery") == Value(true));
    CHECK(values.get("time_to_empty") == Value(3600.0));
    CHECK(ids(values) == std::vector<std::string>{"/bat0", "/kbd", "/mouse"});
}

TEST_CASE("without a laptop battery its fields are neutral but devices stay",
          "[services][battery]") {
    const Faked f;
    auto ups = *snapshot().display;
    ups.kind = "ups";
    auto other = snapshot();
    other.display = ups;
    f.fake->set(other);
    const auto values = f.values();
    CHECK(values.get("available") == Value(false));
    CHECK(values.get("state") == Value());
    CHECK(values.get("on_battery") == Value(false));
    CHECK(values.get("percent") == Value());
    CHECK(ids(values).size() == 3);
    f.fake->set({});
    CHECK(ids(f.values()).empty()); // UPower gone
}

TEST_CASE("the backend follows the feed", "[services][battery]") {
    Faked f;
    CHECK_FALSE(f.fake->following());
    {
        const auto lease = f.service->feeds()->acquire("battery");
        CHECK(f.fake->following());
    }
    f.scheduler.run_until_idle();
    CHECK_FALSE(f.fake->following());
}
