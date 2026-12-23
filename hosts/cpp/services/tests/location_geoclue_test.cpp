#include "lunebar/core/error.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/services/location/geoclue.hpp"

#include "geoclue_world.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::services::location;
using namespace std::chrono_literals;

namespace {

struct World {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    std::optional<fakes::PrivateBus> bus = fakes::PrivateBus::start();
    core::TaskScope scope;
    std::vector<Fix> fixes;

    // Runs `task` to its end; the reason it failed, or empty.
    std::string finish(core::Task<void> task) {
        auto reason = std::make_shared<std::string>("pending");
        scope.spawn(
            [](core::Task<void> each, std::shared_ptr<std::string> out) -> core::Task<void> {
                try {
                    co_await std::move(each);
                    *out = "";
                } catch (const core::Error& error) {
                    *out = error.what();
                }
            },
            std::move(task), reason);
        REQUIRE(loop.pump([&] { return *reason != "pending"; }, 5s));
        return *reason;
    }

    // A client on the bus, or the reason it could not be made.
    std::shared_ptr<Client> make_client(std::string& reason) {
        std::shared_ptr<Client> client;
        reason = finish([](World& world, std::shared_ptr<Client>& out) -> core::Task<void> {
            out = co_await Client::make(
                world.scheduler, world.bus->connect(),
                [&world](Fix fix) { world.fixes.push_back(fix); }, world.scope.stop_token());
        }(*this, client));
        return client;
    }
};

} // namespace

TEST_CASE("a client names itself, starts, and reads each location it is told of",
          "[services][location][geoclue]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    testing::GeoClue geoclue(w.loop, w.bus->connect());
    std::string reason;
    const auto client = w.make_client(reason);
    REQUIRE(client);
    CHECK(geoclue.was_set("DesktopId", "'lunebar'"));
    CHECK(geoclue.was_set("RequestedAccuracyLevel", "4"));
    CHECK(geoclue.was_set("DistanceThreshold", "1000"));
    CHECK(w.finish(client->start(w.scope.stop_token())).empty());
    CHECK(geoclue.starts() == 1);

    geoclue.move_to(48.1, 11.6, 3000.0);
    REQUIRE(w.loop.pump([&] { return w.fixes.size() == 1; }));
    CHECK(w.fixes[0] == fix_of(48.1, 11.6, 3000.0));

    geoclue.move_to(35.0, 139.0, -1.0);
    REQUIRE(w.loop.pump([&] { return w.fixes.size() == 2; }));
    CHECK(w.fixes[1].latitude == 35.0);
    CHECK_FALSE(w.fixes[1].accuracy); // an unknown accuracy is not a number of metres

    client->stop();
    CHECK(w.loop.pump([&] { return geoclue.stops() == 1; }));
}

TEST_CASE("a refused start is GeoClue's reason", "[services][location][geoclue]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    testing::GeoClue geoclue(w.loop, w.bus->connect());
    geoclue.refuse_start();
    std::string reason;
    const auto client = w.make_client(reason);
    REQUIRE(client);
    CHECK_THAT(w.finish(client->start(w.scope.stop_token())),
               Catch::Matchers::ContainsSubstring("disallowed"));
}

TEST_CASE("without GeoClue no client is made", "[services][location][geoclue]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    std::string reason;
    CHECK_FALSE(w.make_client(reason));
    CHECK_FALSE(reason.empty());
}

TEST_CASE("a client that is gone hears no more", "[services][location][geoclue]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    testing::GeoClue geoclue(w.loop, w.bus->connect());
    std::string reason;
    auto client = w.make_client(reason);
    REQUIRE(client);
    const std::weak_ptr weak = client;
    client.reset();
    CHECK(weak.expired());
    geoclue.move_to(1.0, 2.0, 10.0);
    w.loop.pump_for(100ms);
    CHECK(w.fixes.empty());
}
