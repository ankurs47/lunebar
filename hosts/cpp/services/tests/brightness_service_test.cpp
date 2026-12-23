#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/brightness/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::brightness;
using namespace std::chrono_literals;
using contract::HostError;
using contract::Value;

namespace {

Display display(std::string id, Kind kind, std::uint32_t level) {
    Display shown;
    shown.id = std::move(id);
    shown.name = "Monitor";
    shown.kind = kind;
    shown.level = level;
    return shown;
}

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>();
    std::shared_ptr<BrightnessService> service = BrightnessService::make(scheduler, fake);

    Faked() {
        service->feeds()->set_linger(0ms);
        fake->set({.displays = {display("backlight:intel", Kind::Backlight, 40),
                                display("ddc:6", Kind::Ddc, 70)}});
    }
    [[nodiscard]] Value values() const { return service->published()->values(); }
    void write(std::optional<std::string_view> list, const Value& id, const Value& value) {
        service->write(list, id, "level", value);
        scheduler.run_until_idle();
    }
};

} // namespace

TEST_CASE("level is the first display's, and displays list them all", "[services][brightness]") {
    const Faked f;
    CHECK(f.values().get("available") == Value(true));
    CHECK(f.values().get("level") == Value(std::int64_t{40}));
    CHECK(f.values().get("displays").items().size() == 2);
    CHECK(f.values().get("displays").items()[1].get("kind") == Value("ddc"));
}

TEST_CASE("without displays nothing is available", "[services][brightness]") {
    const Faked f;
    f.fake->set({});
    CHECK(f.values().get("available") == Value(false));
    CHECK(f.values().get("level") == Value());
}

TEST_CASE("writes go to the first display or the one named, within the minimum",
          "[services][brightness]") {
    Faked f;
    (void)f.fake->take_requests();
    f.write(std::nullopt, Value(), Value(55.4));
    f.write("displays", Value("ddc:6"), Value(std::int64_t{0}));
    const auto requests = f.fake->take_requests();
    REQUIRE(requests.size() == 2);
    CHECK(requests[0] == std::pair<std::string, std::uint32_t>("backlight:intel", 55));
    CHECK(requests[1] == std::pair<std::string, std::uint32_t>("ddc:6", 1)); // never below `min`
    CHECK(f.service->set_option("min", Value(std::int64_t{10})));
    f.write("displays", Value("ddc:6"), Value(std::int64_t{5}));
    CHECK(f.fake->take_requests().front().second == 10);
}

TEST_CASE("a bad level or field is refused", "[services][brightness]") {
    const Faked f;
    CHECK_THROWS_AS(f.service->write(std::nullopt, Value(), "level", Value("bright")), HostError);
    CHECK_THROWS_AS(f.service->write(std::nullopt, Value(), "name", Value(1.0)), HostError);
    CHECK_THROWS_AS(f.service->write("devices", Value(), "level", Value(1.0)), HostError);
}

TEST_CASE("the options are checked, and ddc reaches the backend", "[services][brightness]") {
    const Faked f;
    CHECK_FALSE(BrightnessService::check_option("ddc", Value("yes")));
    CHECK_FALSE(BrightnessService::check_option("min", Value(150.0)));
    CHECK_FALSE(BrightnessService::check_option("other", Value(true)));
    CHECK(BrightnessService::check_option("min", Value(5.0)));
    (void)f.fake->take_requests();
    CHECK(f.service->set_option("ddc", Value(false)));
    CHECK(f.fake->take_requests().front() == std::pair<std::string, std::uint32_t>("ddc", 0));
    f.service->reset_option("ddc");
    CHECK(f.fake->take_requests().front() == std::pair<std::string, std::uint32_t>("ddc", 1));
}

TEST_CASE("levels and live are followed from their feeds", "[services][brightness]") {
    Faked f;
    CHECK(f.fake->following() == Follow{});
    {
        const auto levels = f.service->feeds()->acquire("levels");
        CHECK(f.fake->following() == Follow{.levels = true, .live = false});
        const auto live = f.service->feeds()->acquire("live");
        CHECK(f.fake->following() == Follow{.levels = true, .live = true});
    }
    f.scheduler.run_until_idle();
    CHECK(f.fake->following() == Follow{});
}
