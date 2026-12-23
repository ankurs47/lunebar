// The locator against a fake GeoClue on a private bus and a time zone of the test's own.
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/platform/gio_file_watcher.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/services/location/locator.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include "geoclue_world.hpp"

#include <catch2/catch_test_macros.hpp>

#include <mutex>

using namespace lunebar;
using namespace lunebar::services::location;
using namespace std::chrono_literals;

namespace {

constexpr auto kTable = "DE\t+5230+01322\tEurope/Berlin\nJP\t+353916+1394441\tAsia/Tokyo\n";

struct Zone {
    std::mutex lock;
    std::string name = "Europe/Berlin";
};

enum class GeoClueIs : unsigned char { Absent, Present };

struct Setup {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    core::ThreadPool pool{1};
    platform::GioFileWatcher watcher{scheduler};
    std::optional<fakes::PrivateBus> bus = fakes::PrivateBus::start();
    testing::TempDir dir;
    std::shared_ptr<Zone> zone = std::make_shared<Zone>();
    std::optional<testing::GeoClue> geoclue;
    std::shared_ptr<Locator> locator;
    int notified = 0;

    explicit Setup(GeoClueIs present, std::chrono::milliseconds timeout = 60s) {
        if (!bus) {
            return;
        }
        if (present == GeoClueIs::Present) {
            geoclue.emplace(loop, bus->connect());
        }
        dir.write("zone1970.tab", kTable);
        std::filesystem::create_symlink("zoneinfo/Europe/Berlin", dir.path() / "localtime");
        locator = Locator::make(scheduler, pool, watcher,
                                {.bus = platform::dbus::Bus::given(bus->connect()),
                                 .zone = [shared = zone]() -> std::optional<std::string> {
                                     const std::scoped_lock hold(shared->lock);
                                     return shared->name;
                                 },
                                 .tzdata = dir.path(),
                                 .localtime = (dir.path() / "localtime").string(),
                                 .timeout = timeout});
        locator->listen([this] { ++notified; });
    }

    ~Setup() {
        locator.reset();
        loop.pump_for(20ms);
    }

    bool until(const std::function<bool()>& done) const { return loop.pump(done, 5s); }
    [[nodiscard]] std::optional<Fix> fix() const { return locator->snapshot(); }
    [[nodiscard]] std::optional<Origin> origin() const {
        return fix().transform([](const Fix& each) { return each.origin; });
    }
    [[nodiscard]] std::optional<double> latitude() const {
        return fix().transform([](const Fix& each) { return each.latitude; });
    }

    // As timedatectl does: the name changes, then `/etc/localtime` is replaced.
    void set_zone(const std::string& name) {
        {
            const std::scoped_lock hold(zone->lock);
            zone->name = name;
        }
        const auto replacement = dir.path() / "localtime.new";
        std::filesystem::create_symlink("zoneinfo/" + name, replacement);
        std::filesystem::rename(replacement, dir.path() / "localtime");
    }
};

} // namespace

#define SKIP_WITHOUT_BUS(setup)                                                                    \
    if (!(setup).bus) {                                                                            \
        SKIP("no dbus-daemon");                                                                    \
    }

TEST_CASE("a GeoClue fix is published and followed, and stopping stops the client",
          "[services][location][locator]") {
    Setup s(GeoClueIs::Present);
    SKIP_WITHOUT_BUS(s);
    s.locator->follow(true);
    REQUIRE(s.until([&] { return s.geoclue->starts() == 1; }));
    s.geoclue->move_to(48.1, 11.6, 3000.0);
    REQUIRE(s.until([&] { return s.notified > 0; }));
    CHECK(s.fix() == fix_of(48.1, 11.6, 3000.0));
    CHECK(s.geoclue->was_set("DesktopId", "'lunebar'"));
    CHECK(s.geoclue->was_set("DistanceThreshold", "1000"));
    s.geoclue->move_to(35.0, 139.0, 500.0);
    CHECK(s.until([&] { return s.latitude() == 35.0; }));
    s.locator->follow(false);
    CHECK(s.until([&] { return s.geoclue->stops() == 1; }));
    CHECK(s.latitude() == 35.0); // stopped keeps the last fix
}

TEST_CASE("a refusal falls back to the time zone at once", "[services][location][locator]") {
    Setup s(GeoClueIs::Present);
    SKIP_WITHOUT_BUS(s);
    s.geoclue->refuse_start();
    s.locator->follow(true);
    REQUIRE(s.until([&] { return s.notified > 0; }));
    const auto fix = s.fix();
    REQUIRE(fix);
    CHECK(fix->latitude == 52.5);
    CHECK_FALSE(fix->accuracy);
    CHECK(fix->origin == Origin::TimeZone);
}

TEST_CASE("without GeoClue the time zone answers", "[services][location][locator]") {
    Setup s(GeoClueIs::Absent);
    SKIP_WITHOUT_BUS(s);
    s.locator->follow(true);
    REQUIRE(s.until([&] { return s.notified > 0; }));
    CHECK(s.origin() == Origin::TimeZone);
}

TEST_CASE("a silent GeoClue is waited for until the timeout", "[services][location][locator]") {
    Setup s(GeoClueIs::Present, 300ms);
    SKIP_WITHOUT_BUS(s);
    s.geoclue->hold_start();
    s.locator->follow(true);
    s.loop.pump_for(50ms);
    CHECK(s.notified == 0); // pending while GeoClue may still answer
    REQUIRE(s.until([&] { return s.notified > 0; }));
    CHECK(s.origin() == Origin::TimeZone);
}

TEST_CASE("a new time zone moves the fallback and one without a city is no location",
          "[services][location][locator]") {
    Setup s(GeoClueIs::Present);
    SKIP_WITHOUT_BUS(s);
    s.geoclue->refuse_start();
    s.locator->follow(true);
    REQUIRE(s.until([&] { return s.latitude() == 52.5; }));
    s.set_zone("Asia/Tokyo");
    REQUIRE(s.until([&] { return s.latitude() && std::abs(*s.latitude() - 35.6544) < 1e-3; }));
    s.set_zone("UTC");
    CHECK(s.until([&] { return !s.fix(); }));
}

TEST_CASE("stopping while the client is made never starts it", "[services][location][locator]") {
    Setup s(GeoClueIs::Present);
    SKIP_WITHOUT_BUS(s);
    s.locator->follow(true);
    s.locator->follow(false);
    s.loop.pump_for(300ms);
    CHECK(s.geoclue->starts() == 0);
    CHECK(s.notified == 0);
}

TEST_CASE("stopping during start stops the client at once", "[services][location][locator]") {
    Setup s(GeoClueIs::Present);
    SKIP_WITHOUT_BUS(s);
    s.geoclue->hold_start();
    s.locator->follow(true);
    REQUIRE(s.until([&] { return s.geoclue->starts() == 1; }));
    const auto stopped = core::Clock::now();
    s.locator->follow(false);
    CHECK(s.until([&] { return s.geoclue->stops() == 1; }));
    CHECK(core::Clock::now() - stopped < 1s);
}

TEST_CASE("a start that completes after the stop is stopped again",
          "[services][location][locator]") {
    Setup s(GeoClueIs::Present);
    SKIP_WITHOUT_BUS(s);
    s.geoclue->hold_start();
    s.locator->follow(true);
    REQUIRE(s.until([&] { return s.geoclue->starts() == 1; }));
    s.locator->follow(false);
    REQUIRE(s.until([&] { return s.geoclue->stops() == 1; }));
    s.geoclue->release_start();
    CHECK(s.until([&] { return s.geoclue->stops() == 2; }));
    CHECK(s.notified == 0);
}

TEST_CASE("a start answered after a newer session began doesn't stop it",
          "[services][location][locator]") {
    Setup s(GeoClueIs::Present);
    SKIP_WITHOUT_BUS(s);
    s.geoclue->hold_start();
    s.locator->follow(true);
    REQUIRE(s.until([&] { return s.geoclue->starts() == 1; }));
    s.locator->follow(false);
    REQUIRE(s.until([&] { return s.geoclue->stops() == 1; }));
    s.locator->follow(true);
    REQUIRE(s.until([&] { return s.geoclue->starts() == 2; }));
    s.geoclue->release_start();
    s.loop.pump_for(300ms);
    CHECK(s.geoclue->stops() == 1);
}

TEST_CASE("reading the same zone again tells nobody", "[services][location][locator]") {
    Setup s(GeoClueIs::Absent);
    SKIP_WITHOUT_BUS(s);
    s.locator->follow(true);
    REQUIRE(s.until([&] { return s.notified == 1; }));
    s.set_zone("Europe/Berlin");
    s.loop.pump_for(300ms);
    CHECK(s.notified == 1);
    s.set_zone("Asia/Tokyo");
    CHECK(s.until([&] { return s.notified == 2; }));
}

TEST_CASE("the locator is freed once it is stopped", "[services][location][locator]") {
    Setup s(GeoClueIs::Present);
    SKIP_WITHOUT_BUS(s);
    s.locator->follow(true);
    s.locator->follow(false);
    const std::weak_ptr weak = s.locator;
    s.locator.reset();
    s.loop.pump_for(100ms);
    CHECK(weak.expired());
}
