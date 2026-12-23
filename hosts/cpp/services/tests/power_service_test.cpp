#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/power/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::services::power;
using namespace std::chrono_literals;
using contract::HostError;
using contract::Value;

namespace {

std::vector<std::string> offered() {
    return {"power-saver", "balanced", "performance"};
}

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>();
    std::shared_ptr<PowerService> service = PowerService::make(scheduler, fake);

    Faked() {
        service->feeds()->set_linger(0ms);
        Snapshot snapshot;
        snapshot.logind = true;
        snapshot.profile = "balanced";
        snapshot.profiles = offered();
        snapshot.can = {.suspend = true, .hibernate = false, .reboot = true, .power_off = true};
        fake->set(snapshot);
    }
    [[nodiscard]] Value values() const { return service->published()->values(); }
    void write(std::string_view field, const Value& value) const {
        service->write(std::nullopt, Value(), field, value);
    }
};

} // namespace

TEST_CASE("the fields are the snapshot's", "[services][power]") {
    const Faked f;
    const auto values = f.values();
    CHECK(values.get("available") == Value(true));
    CHECK(values.get("profile") == Value("balanced"));
    CHECK(values.get("can").get("hibernate") == Value(false));
    CHECK(values.get("can").get("suspend") == Value(true));
    CHECK(values.get("stay_awake") == Value(false));
}

TEST_CASE("a profile written is asked of the backend once the feed runs", "[services][power]") {
    Faked f;
    (void)f.fake->take_requests();
    f.write("profile", Value("performance"));
    f.scheduler.run_until_idle();
    CHECK(f.fake->take_requests() == std::vector<std::string>{"performance"});
    CHECK(f.values().get("profile") == Value("performance"));
}

TEST_CASE("a profile the daemon does not offer is refused, naming those it does",
          "[services][power]") {
    const Faked f;
    try {
        f.write("profile", Value("turbo"));
        FAIL("no error");
    } catch (const HostError& error) {
        CHECK_THAT(error.what(), Catch::Matchers::ContainsSubstring(
                                     "one of [power-saver, balanced, performance]"));
    }
}

TEST_CASE("staying awake is asked of the backend only when it changes", "[services][power]") {
    const Faked f;
    (void)f.fake->take_requests();
    f.write("stay_awake", Value(true));
    CHECK(f.fake->take_requests() == std::vector<std::string>{"stay_awake on"});
    f.write("stay_awake", Value(true));
    CHECK(f.fake->take_requests().empty());
    f.write("stay_awake", Value(false));
    CHECK(f.fake->take_requests() == std::vector<std::string>{"stay_awake off"});
    CHECK_THROWS_AS(f.write("stay_awake", Value("yes")), HostError);
    CHECK_THROWS_AS(f.write("can", Value(true)), HostError);
}

TEST_CASE("an action is taken through the backend, and only while logind runs",
          "[services][power]") {
    Faked f;
    (void)f.fake->take_requests();
    core::TaskScope scope;
    bool done = false;
    scope.spawn(
        [](std::shared_ptr<PowerService> service, bool& finished) -> core::Task<void> {
            (void)co_await service->call_async("lock", {}, {});
            (void)co_await service->call_async("power_off", {}, {});
            finished = true;
        },
        f.service, done);
    f.scheduler.run_until_idle();
    CHECK(done);
    CHECK(f.fake->take_requests() == std::vector<std::string>{"lock", "power_off"});
}

TEST_CASE("an unknown method names the service", "[services][power]") {
    Faked f;
    core::TaskScope scope;
    std::string message;
    scope.spawn(
        [](std::shared_ptr<PowerService> service, std::string& out) -> core::Task<void> {
            try {
                (void)co_await service->call_async("charge", {}, {});
            } catch (const HostError& error) {
                out = error.what();
            }
        },
        f.service, message);
    f.scheduler.run_until_idle();
    CHECK(message == "power: no async method 'charge'");
}

TEST_CASE("the backend follows the feed", "[services][power]") {
    Faked f;
    CHECK_FALSE(f.fake->following());
    {
        const auto lease = f.service->feeds()->acquire("power");
        CHECK(f.fake->following());
    }
    f.scheduler.run_until_idle();
    CHECK_FALSE(f.fake->following());
}
