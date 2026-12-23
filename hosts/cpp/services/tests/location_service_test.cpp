#include "lunebar/services/location/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::location;
using namespace std::chrono_literals;
using contract::Value;

namespace {

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>();
    std::shared_ptr<LocationService> service = LocationService::make(scheduler, fake);

    Faked() { service->feeds()->set_linger(0ms); }

    [[nodiscard]] Value value(std::string_view field) const {
        return service->published()->values().get(field);
    }
};

} // namespace

TEST_CASE("the fields are pending until the first answer, then a fix or no location",
          "[services][location]") {
    Faked f;
    CHECK_FALSE(f.service->published()->is_ready());
    f.fake->set(fix_of(52.5, 13.4, std::nullopt, Origin::TimeZone));
    CHECK(f.service->published()->is_ready());
    CHECK(f.value("available") == Value(true));
    CHECK(f.value("latitude") == Value(52.5));
    CHECK(f.value("accuracy") == Value());
    CHECK(f.value("source") == Value("time_zone"));
    f.fake->set(std::nullopt);
    CHECK(f.value("available") == Value(false));
    CHECK(f.value("longitude") == Value());
    CHECK(f.value("source") == Value());
}

TEST_CASE("a fix's accuracy and origin are published", "[services][location]") {
    Faked f;
    f.fake->set(fix_of(48.1, 11.6, 3000.0));
    CHECK(f.value("accuracy") == Value(3000.0));
    CHECK(f.value("source") == Value("geoclue"));
}

TEST_CASE("the backend follows the feed and stops when it is unread", "[services][location]") {
    Faked f;
    CHECK_FALSE(f.fake->following());
    auto lease = f.service->feeds()->acquire("location");
    CHECK(f.fake->following());
    lease.reset();
    CHECK_FALSE(f.fake->following());
}
