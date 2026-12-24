#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/bluetooth/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::bluetooth;
using namespace std::chrono_literals;
using contract::Value;

namespace {

constexpr auto kPods = "00:11:22:33:44:55";

Snapshot snapshot() {
    Device pods;
    pods.id = kPods;
    pods.name = "Pods";
    pods.icon = "audio-headset";
    pods.paired = true;
    pods.battery = 80.0;
    Snapshot result;
    result.available = true;
    result.powered = true;
    result.devices = {pods};
    return result;
}

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>();
    std::shared_ptr<BluetoothService> service = BluetoothService::make(scheduler, fake);

    Faked() {
        service->feeds()->set_linger(0ms);
        fake->set(snapshot());
    }

    // How an async method ended: its error text, or empty.
    std::string settle(std::string method, contract::ValueArray args) {
        core::TaskScope scope;
        auto outcome = std::make_shared<std::string>("pending");
        scope.spawn(
            [](std::shared_ptr<BluetoothService> each, std::string name, contract::ValueArray given,
               std::shared_ptr<std::string> out) -> core::Task<void> {
                try {
                    (void)co_await each->call_async(std::move(name), std::move(given), {});
                    *out = "";
                } catch (const contract::HostError& error) {
                    *out = error.what();
                }
            },
            service, std::move(method), std::move(args), outcome);
        scheduler.run_until_idle();
        scheduler.advance(std::chrono::milliseconds::zero());
        scheduler.run_until_idle();
        return *outcome;
    }
};

} // namespace

TEST_CASE("the hold follows discovery and the feed the devices", "[services][bluetooth]") {
    Faked f;
    CHECK(f.fake->following() == Follow{});
    auto devices = f.service->feeds()->acquire("devices");
    CHECK(f.fake->following() == Follow{.devices = true, .discovery = false});
    auto hold = f.service->feeds()->acquire("discovery");
    CHECK(f.fake->following() == Follow{.devices = true, .discovery = true});
    devices.reset();
    hold.reset();
    CHECK(f.fake->following() == Follow{});
}

TEST_CASE("methods ask by address and reject with the reason", "[services][bluetooth]") {
    Faked f;
    CHECK(f.settle("connect_device", {Value(kPods)}).empty());
    auto off = snapshot();
    off.powered = false;
    f.fake->set(off);
    CHECK(f.settle("pair_device", {Value(kPods)}) == "bluetooth: pair: Not Ready");
    CHECK(f.settle("forget_device", {Value("nope")}) == "bluetooth: forget: no such device");
    const std::vector<Request> expected = {Request::connect(kPods), Request::pair(kPods),
                                           Request::forget("nope")};
    CHECK(f.fake->take_requests() == expected);
    CHECK_FALSE(f.settle("connect_device", {}).empty());
    CHECK_FALSE(f.settle("nope", {Value(kPods)}).empty());
}

TEST_CASE("power and trust are written through the setter", "[services][bluetooth]") {
    Faked f;
    f.service->write(std::nullopt, Value(), "powered", Value(false));
    f.service->write("devices", Value(kPods), "trusted", Value(true));
    f.scheduler.run_until_idle();
    // Already trusted, as the fake confirmed it: nothing sent.
    f.service->write("devices", Value(kPods), "trusted", Value(true));
    f.scheduler.run_until_idle();
    const std::vector<Request> expected = {Request::set_powered(false),
                                           Request::set_trusted(kPods, true)};
    CHECK(f.fake->take_requests() == expected);
    CHECK_THROWS(f.service->write(std::nullopt, Value(), "powered", Value("on")));
    CHECK_THROWS(f.service->write(std::nullopt, Value(), "discovering", Value(true)));
    CHECK_THROWS(f.service->write("devices", Value("x"), "trusted", Value(true)));
}

TEST_CASE("an async call answers on the next turn", "[services][bluetooth]") {
    Faked f;
    core::TaskScope scope;
    auto done = std::make_shared<bool>(false);
    scope.spawn(
        [](std::shared_ptr<BluetoothService> each, std::shared_ptr<bool> out) -> core::Task<void> {
            (void)co_await each->call_async("connect_device", {Value(kPods)}, {});
            *out = true;
        },
        f.service, done);
    f.scheduler.run_until_idle();
    CHECK_FALSE(*done);
    f.scheduler.advance(std::chrono::milliseconds::zero());
    f.scheduler.run_until_idle();
    CHECK(*done);
}
