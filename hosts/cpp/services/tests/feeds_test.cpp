#include "lunebar/services/feeds.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace std::chrono_literals;
using services::Feeds;

namespace {

struct Recorded {
    testing::FakeScheduler scheduler;
    std::shared_ptr<Feeds> feeds = Feeds::make(scheduler, {"a", "b"});
    std::vector<std::pair<std::string, bool>> log;

    explicit Recorded(std::chrono::milliseconds linger) {
        feeds->set_linger(linger);
        feeds->listen([this](std::string_view name, bool running) {
            log.emplace_back(std::string(name), running);
        });
    }
};

using Log = std::vector<std::pair<std::string, bool>>;

} // namespace

TEST_CASE("a feed runs while leased and stops with the last lease", "[services][feeds]") {
    Recorded watch(0ms);
    auto first = watch.feeds->acquire("a");
    auto second = watch.feeds->acquire("a");
    REQUIRE(first);
    REQUIRE(second);
    CHECK(watch.feeds->running("a"));
    CHECK_FALSE(watch.feeds->running("b"));
    first.reset();
    CHECK(watch.feeds->running("a"));
    second.reset();
    CHECK_FALSE(watch.feeds->running("a"));
    CHECK(watch.log == Log{{"a", true}, {"a", false}});
    CHECK_FALSE(watch.feeds->acquire("nope"));
}

TEST_CASE("feeds are described as running, lingering or stopped", "[services][feeds]") {
    Recorded watch(60s);
    auto lease = watch.feeds->acquire("a");
    auto described = watch.feeds->describe();
    REQUIRE(described.size() == 2);
    CHECK(described[0].state == Feeds::State::Running);
    CHECK(described[0].leases == 1);
    CHECK(described[1].state == Feeds::State::Stopped);
    lease.reset();
    described = watch.feeds->describe();
    CHECK(described[0].state == Feeds::State::Lingering);
    CHECK(described[0].leases == 0);
}

TEST_CASE("a feed lingers and a new lease keeps it", "[services][feeds]") {
    Recorded watch(20ms);
    watch.feeds->acquire("a").reset();
    CHECK(watch.feeds->running("a")); // lingers
    auto lease = watch.feeds->acquire("a");
    watch.scheduler.advance(40ms);
    CHECK(watch.feeds->running("a")); // the new lease cancelled the linger
    lease.reset();
    watch.scheduler.advance(19ms);
    CHECK(watch.feeds->running("a"));
    watch.scheduler.advance(2ms);
    CHECK_FALSE(watch.feeds->running("a"));
    CHECK(watch.log == Log{{"a", true}, {"a", false}});
}

TEST_CASE("a touch runs a feed for a while even without linger", "[services][feeds]") {
    Recorded watch(0ms);
    watch.feeds->touch("b");
    watch.scheduler.advance(4s);
    CHECK(watch.feeds->running("b")); // long enough for a write's confirmation
    watch.feeds->acquire("b").reset();
    CHECK(watch.feeds->running("b")); // a lease coming and going does not cut the touch short
    watch.feeds->acquire("a").reset();
    CHECK_FALSE(watch.feeds->running("a")); // an untouched feed stops with its last lease
    watch.scheduler.advance(2s);
    CHECK_FALSE(watch.feeds->running("b"));
}

TEST_CASE("a lease outlives its feeds", "[services][feeds]") {
    std::optional<services::Lease> lease;
    {
        Recorded watch(0ms);
        lease = watch.feeds->acquire("a");
    }
    lease.reset(); // nothing to release, and no crash
}

TEST_CASE("a listener may acquire a feed while it hears one start", "[services][feeds]") {
    testing::FakeScheduler scheduler;
    const auto feeds = Feeds::make(scheduler, {"a", "b"});
    std::optional<services::Lease> second;
    feeds->listen([&](std::string_view name, bool running) {
        if (name == "a" && running) {
            second = feeds->acquire("b");
        }
    });
    const auto first = feeds->acquire("a");
    CHECK(feeds->running("b"));
}

TEST_CASE("a table's holds are feeds of their own", "[services][feeds]") {
    testing::FakeScheduler scheduler;
    const auto feeds = Feeds::for_table(scheduler, contract::services::tables::kBrightness);
    CHECK(feeds->acquire("levels"));
    CHECK(feeds->acquire("live"));
    CHECK_FALSE(feeds->acquire("fast"));
}
