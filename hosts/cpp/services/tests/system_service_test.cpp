#include "lunebar/core/thread_pool.hpp"
#include "lunebar/services/system/monitor.hpp"
#include "lunebar/services/system/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::system;
using namespace std::chrono_literals;
using contract::Value;

namespace {

Snapshot snapshot() {
    Snapshot found;
    found.available = true;
    found.cpu = 23.0;
    found.cpu_history = {20.0, 23.0};
    found.cpu_model = "AMD Ryzen 7 3700X";
    found.threads = 16;
    found.memory = Memory{.total = 1000, .available = 640, .cached = 200};
    found.load = std::array<double, 3>{1.5, 1.25, 1.0};
    found.uptime = 60.0;
    found.cores = {{.id = "cpu0", .usage = 10.0, .frequency = std::nullopt}};
    found.disks = {{.mount = "/",
                    .device = "/dev/nvme0n1p3",
                    .fs = "btrfs",
                    .total = 1000,
                    .used = 580,
                    .available = 380}};
    found.processes = {{.pid = 42, .name = "firefox", .cpu = 18.4, .memory = 62}};
    return found;
}

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>();
    std::shared_ptr<SystemService> service = SystemService::make(scheduler, fake);

    Faked() {
        service->feeds()->set_linger(0ms);
        fake->set(snapshot());
    }
    [[nodiscard]] Value values() const { return service->published()->values(); }
};

} // namespace

TEST_CASE("memory is a record and no swap has no percent", "[services][system]") {
    const Faked f;
    const auto values = f.values();
    const auto& memory = values.get("memory");
    CHECK(memory.get("used") == Value(360.0));
    CHECK(memory.get("percent") == Value(36.0));
    CHECK(values.get("swap").get("total") == Value(0.0));
    CHECK(values.get("swap").get("percent").is_null());
    CHECK(values.get("load") == Value::array({Value(1.5), Value(1.25), Value(1.0)}));
}

TEST_CASE("before a reading records keep their keys", "[services][system]") {
    testing::FakeScheduler scheduler;
    const auto service = SystemService::make(scheduler, std::make_shared<FakeBackend>());
    const auto values = service->published()->values();
    CHECK(values.get("memory").get("percent").is_null());
    CHECK(values.get("swap").get("used").is_null());
    CHECK(values.get("cpu").is_null());
    CHECK_FALSE(service->published()->is_ready());
}

TEST_CASE("disks and processes have their shares", "[services][system]") {
    const Faked f;
    const auto values = f.values();
    const auto& disks = values.get("disks").items();
    REQUIRE(disks.size() == 1);
    // Of what's usable: the root reserve isn't counted as free or as used.
    CHECK(disks[0].get("percent") == Value(580.0 * 100.0 / 960.0));
    const auto& processes = values.get("processes").items();
    REQUIRE(processes.size() == 1);
    CHECK(processes[0].get("id") == Value(42));
    CHECK(processes[0].get("memory_percent") == Value(6.2));
}

TEST_CASE("each feed follows its part", "[services][system]") {
    const Faked f;
    const auto feeds = f.service->feeds();
    auto totals = feeds->acquire("totals");
    CHECK(f.fake->following() == Follow{.totals = true});
    auto processes = feeds->acquire("processes");
    CHECK(f.fake->following() == Follow{.totals = true, .details = false, .processes = true});
    totals.reset();
    processes.reset();
    CHECK(f.fake->following() == Follow{});
}

TEST_CASE("the interval is checked and reaches each backend", "[services][system]") {
    const Faked f;
    CHECK_FALSE(f.service->set_option("interval", Value(0.5)));
    CHECK_FALSE(f.service->set_option("interval", Value("2")));
    CHECK_FALSE(f.service->set_option("interval", Value(1e300))); // no overflow
    CHECK_FALSE(f.service->set_option("interval", Value(std::numeric_limits<double>::quiet_NaN())));
    CHECK_FALSE(f.service->set_option("speed", Value(5)));
    CHECK(f.values().get("interval") == Value(2.0)); // the default, before any is set
    REQUIRE(f.service->set_option("interval", Value(5)));
    CHECK(f.fake->take_requests() == std::vector<double>{5.0});
    CHECK(f.values().get("interval") == Value(5.0));
    f.service->reset_option("interval");
    CHECK(f.fake->take_requests() == std::vector<double>{2.0});
    CHECK(f.values().get("interval") == Value(2.0));
    f.service->reset_option("interval");
    CHECK(f.fake->take_requests().empty()); // nothing was set

    REQUIRE(f.service->set_option("interval", Value(5)));
    const auto swapped = std::make_shared<FakeBackend>();
    f.service->use_backend(swapped);
    CHECK(swapped->take_requests() == std::vector<double>{5.0}); // a new backend is told
}

TEST_CASE("an option is checked without a service", "[services][system]") {
    CHECK(SystemService::check_option("interval", Value(3)));
    CHECK_FALSE(SystemService::check_option("interval", Value(0)));
    const auto unknown = SystemService::check_option("speed", Value(3));
    REQUIRE_FALSE(unknown);
    CHECK(unknown.error() == "not an option");
}

TEST_CASE("the service does not outlive its readers", "[services][system]") {
    testing::FakeScheduler scheduler;
    const auto fake = std::make_shared<FakeBackend>();
    std::weak_ptr<SystemService> weak;
    {
        const auto service = SystemService::make(scheduler, fake);
        weak = service;
    }
    CHECK(weak.expired());
    fake->set(snapshot()); // the backend's listener is gone with it
}

namespace {

constexpr Follow kTotals{.totals = true};
constexpr Follow kBoth{.totals = true, .details = true};

struct Monitored {
    testing::FakeScheduler scheduler;
    core::ThreadPool pool{1};
    std::shared_ptr<Monitor> monitor = Monitor::make(scheduler, pool);

    int delivered = 0;

    Monitored() {
        monitor->listen([this] { ++delivered; });
    }

    // Waits for the next reading the pool made to be delivered: any other post (and a loaded
    // runner being slow) is waited past, not taken for the reading. Counted, not compared with
    // the count at the call: a fast pool's reading may be delivered inside the `advance` or
    // `follow` that asked for it, before this is called.
    void deliver() {
        ++awaited_;
        while (delivered < awaited_) {
            REQUIRE(scheduler.wait_and_drain(30s));
        }
    }

private:
    int awaited_ = 0;
};

} // namespace

TEST_CASE("a start reads at once, again shortly, then every interval", "[services][system]") {
    Monitored m;
    const int& changes = m.delivered;
    m.monitor->follow(kTotals);
    m.deliver();
    CHECK(changes == 1);
    CHECK(m.monitor->snapshot().available);
    CHECK(m.monitor->snapshot().cpu_model); // the first reading asks for the model
    m.scheduler.advance(Monitor::kSecondRead);
    m.deliver();
    CHECK(changes == 2);
    CHECK(m.monitor->snapshot().cpu_history.size() <= 1);
    m.scheduler.advance(kDefaultInterval);
    m.deliver();
    CHECK(changes == 3);
    m.monitor->follow({});
    CHECK_FALSE(m.monitor->timer_pending());
}

TEST_CASE("the history is cleared after a stop only", "[services][system]") {
    Monitored m;
    m.monitor->follow(kTotals);
    m.deliver();
    m.scheduler.advance(Monitor::kSecondRead);
    m.deliver();
    m.monitor->follow(kBoth);
    m.deliver();
    m.monitor->follow({});
    CHECK_FALSE(m.monitor->timer_pending());
    m.monitor->follow(kTotals);
    CHECK(m.monitor->snapshot().cpu_history.empty()); // started from stopped
    m.deliver();
    m.monitor->follow({});
}

TEST_CASE("a reading that comes after a stop is dropped", "[services][system]") {
    Monitored m;
    m.monitor->follow(kTotals);
    m.monitor->follow({});
    std::this_thread::sleep_for(50ms);
    m.scheduler.run_until_idle();
    CHECK(m.delivered == 0);
}

TEST_CASE("an interval set while starting keeps the quick second read", "[services][system]") {
    Monitored m;
    m.monitor->follow(kTotals);
    m.monitor->set_interval(5s);
    m.deliver();
    m.scheduler.advance(Monitor::kSecondRead);
    m.deliver();
    m.scheduler.advance(4s); // the old interval is not what is waited
    CHECK(m.scheduler.pending_posts() == 0);
    m.scheduler.advance(1s);
    m.deliver();
    m.monitor->follow({});
}

TEST_CASE("a listener that drops the last owner does not destroy the monitor under its reading",
          "[services][system]") {
    testing::FakeScheduler scheduler;
    core::ThreadPool pool{1};
    auto monitor = Monitor::make(scheduler, pool);
    const std::weak_ptr<Monitor> weak = monitor;
    monitor->listen([&monitor] { monitor.reset(); });
    monitor->follow(kTotals);
    // Not `monitor->`: the listener resets it.
    REQUIRE(scheduler.wait_and_drain(5s));
    scheduler.run_until_idle();
    CHECK(weak.expired());
}
