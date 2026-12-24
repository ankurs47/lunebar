#include "lunebar/core/error.hpp"
#include "lunebar/services/network/waits.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::network;
using namespace std::chrono_literals;

namespace {

template <typename T> Glib::VariantBase of(const T& value) {
    return Glib::Variant<T>::create(value);
}

// A model with one active connection in `state` (none for 0), and a Wi-Fi device last scanned at
// `scanned`.
Model model(std::uint32_t state, std::int64_t scanned) {
    Model found;
    if (state != 0) {
        found.active["/AC/1"] = {{"State", of(state)}};
    }
    found.wireless["/D/1"] = {{"LastScan", of(scanned)}};
    return found;
}

// How a wait ended: the error text, "ok", or "pending".
struct Waiting {
    testing::FakeScheduler scheduler;
    Waits waits{scheduler};
    core::TaskScope scope;
    std::shared_ptr<std::string> result = std::make_shared<std::string>("pending");

    void start(Until what, const Model& now) {
        scope.spawn(
            [](core::Task<void> wait, std::shared_ptr<std::string> out) -> core::Task<void> {
                try {
                    co_await std::move(wait);
                    *out = "ok";
                } catch (const core::Error& error) {
                    *out = error.what();
                }
            },
            waits.until(std::move(what), now), result);
        scheduler.run_until_idle();
    }
};

} // namespace

TEST_CASE("an activation that is done already ends at once", "[services][network]") {
    Waiting w;
    w.start(Until::activated("/AC/1"), model(2, 0));
    CHECK(*w.result == "ok");
    CHECK(w.waits.pending() == 0);
}

TEST_CASE("an activation waits to be activated, and fails when deactivated",
          "[services][network]") {
    Waiting w;
    w.start(Until::activated("/AC/1"), model(1, 0));
    CHECK(*w.result == "pending");
    w.waits.check(model(1, 0));
    w.scheduler.run_until_idle();
    CHECK(*w.result == "pending");
    w.waits.check(model(2, 0));
    w.scheduler.run_until_idle();
    CHECK(*w.result == "ok");
    CHECK(w.waits.pending() == 0);

    Waiting failing;
    failing.start(Until::activated("/AC/1"), model(1, 0));
    failing.waits.check(model(4, 0));
    failing.scheduler.run_until_idle();
    CHECK(*failing.result == "couldn't connect");
}

TEST_CASE("an activation that was listed and is gone failed", "[services][network]") {
    Waiting w;
    w.start(Until::activated("/AC/1"), model(0, 0)); // not listed yet: wait
    w.waits.check(model(0, 0));
    w.scheduler.run_until_idle();
    CHECK(*w.result == "pending");
    w.waits.check(model(1, 0));
    w.waits.check(model(0, 0));
    w.scheduler.run_until_idle();
    CHECK(*w.result == "couldn't connect");
}

TEST_CASE("an activation that takes too long times out", "[services][network]") {
    Waiting w;
    w.start(Until::activated("/AC/1"), model(1, 0));
    w.scheduler.advance(Waits::kActivatedWithin);
    CHECK(*w.result == "timed out");
    CHECK(w.waits.pending() == 0);
}

TEST_CASE("a scan waits for the last scan to move, and takes what it has after a while",
          "[services][network]") {
    Waiting w;
    w.start(Until::scanned(100), model(0, 100));
    CHECK(*w.result == "pending");
    w.waits.check(model(0, 250));
    w.scheduler.run_until_idle();
    CHECK(*w.result == "ok");

    Waiting slow;
    slow.start(Until::scanned(100), model(0, 100));
    slow.scheduler.advance(Waits::kScannedWithin);
    CHECK(*slow.result == "ok");
    CHECK(slow.waits.pending() == 0);
    CHECK(last_scan(Model{}) == -1);
}

TEST_CASE("a wait dropped before it ran leaves nothing behind", "[services][network]") {
    testing::FakeScheduler scheduler;
    Waits waits(scheduler);
    {
        auto dropped = waits.until(Until::activated("/AC/1"), model(1, 0));
        CHECK(waits.pending() == 1);
    }
    CHECK(waits.pending() == 0);
}

TEST_CASE("every wait fails when the session ends", "[services][network]") {
    Waiting w;
    w.start(Until::activated("/AC/1"), model(1, 0));
    w.waits.fail_all("stopped following NetworkManager");
    w.scheduler.run_until_idle();
    CHECK(*w.result == "stopped following NetworkManager");
}
