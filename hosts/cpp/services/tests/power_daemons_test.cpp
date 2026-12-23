#include "lunebar/fakes/fake_object.hpp"
#include "lunebar/fakes/private_bus.hpp"
#include "lunebar/platform/dbus/logind.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/services/power/daemons.hpp"

#include "../../platform/tests/test_context.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace lunebar;
using namespace lunebar::services::power;
using lunebar::platform::dbus::Bus;
using lunebar::services::Write;

namespace {

constexpr auto kName = "org.freedesktop.UPower.PowerProfiles";
constexpr auto kPath = "/org/freedesktop/UPower/PowerProfiles";
constexpr auto kXml = R"(<node>
  <interface name="org.freedesktop.UPower.PowerProfiles">
    <property name="ActiveProfile" type="s" access="readwrite"/>
    <property name="PerformanceDegraded" type="s" access="read"/>
    <property name="Profiles" type="aa{sv}" access="read"/>
  </interface>
</node>)";

struct Running {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    std::optional<fakes::PrivateBus> bus = fakes::PrivateBus::start();
    core::TaskScope scope;

    std::shared_ptr<Daemons> daemons() {
        return Daemons::make(scheduler, Bus::given(bus->connect()), [](const auto&) {
            struct Held final : StayAwake {
                [[nodiscard]] bool wanted() const override { return on; }
                void set(bool value) override { on = value; }
                bool on = false;
            };
            return std::make_shared<Held>();
        });
    }

    // How a write ended: its error text, or empty.
    std::optional<std::string> finish(Write write) {
        std::optional<std::string> outcome;
        scope.spawn(
            [](Write pending, std::optional<std::string>& out) -> core::Task<void> {
                try {
                    co_await std::move(pending);
                    out = "";
                } catch (const core::Error& error) {
                    out = error.what();
                }
            },
            std::move(write), outcome);
        REQUIRE(loop.pump([&] { return outcome.has_value(); }, std::chrono::seconds(8)));
        return outcome;
    }
};

} // namespace

TEST_CASE("logind's presence follows its name on the bus", "[services][power][daemons]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto daemons = r.daemons();
    r.loop.pump([&] { return false; }, std::chrono::milliseconds(100));
    CHECK_FALSE(daemons->snapshot().logind);
    std::optional<platform::dbus::NameOwner> owner;
    owner.emplace(r.bus->connect(), platform::dbus::logind::kName, [](bool) {});
    REQUIRE(r.loop.pump([&] { return daemons->snapshot().logind; }));
    owner.reset();
    REQUIRE(r.loop.pump([&] { return !daemons->snapshot().logind; }));
    // GIO frees the owner's closures in an idle after `unown_name`; leak checking runs before.
    r.loop.pump([&] { return false; }, std::chrono::milliseconds(50));
}

TEST_CASE("the profile fields come from power-profiles-daemon and a write reaches it",
          "[services][power][daemons]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto server = r.bus->connect();
    platform::dbus::NameOwner owner(server, kName, [](bool) {});
    fakes::FakeObject object(server, kPath, kXml);
    object.set_property("ActiveProfile", "'balanced'", false);
    object.set_property("PerformanceDegraded", "''", false);
    object.set_property("Profiles",
                        "[{'Profile': <'performance'>}, {'Profile': <'power-saver'>}, "
                        "{'Profile': <'balanced'>}]",
                        false);

    const auto daemons = r.daemons();
    daemons->follow(true);
    REQUIRE(r.loop.pump([&] { return daemons->snapshot().profile.has_value(); }));
    CHECK(daemons->snapshot().profile == "balanced");
    CHECK(daemons->snapshot().profiles ==
          std::vector<std::string>{"power-saver", "balanced", "performance"});

    CHECK(r.finish(daemons->set_profile("performance")) == std::optional<std::string>(""));
    const auto calls = object.calls();
    CHECK(std::ranges::any_of(calls, [](const std::string& call) {
        return call.starts_with("set ActiveProfile") && call.contains("performance");
    }));

    // Stopping keeps the fields, and a write after it is refused.
    daemons->follow(false);
    CHECK(daemons->snapshot().profile.has_value());
    CHECK(r.finish(daemons->set_profile("balanced")) ==
          std::optional<std::string>("power-profiles-daemon isn't followed"));
}

TEST_CASE("a profile written while power-profiles-daemon is not running is refused",
          "[services][power][daemons]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto daemons = r.daemons();
    daemons->follow(true);
    CHECK(r.finish(daemons->set_profile("balanced")) ==
          std::optional<std::string>("power-profiles-daemon isn't running"));
}

TEST_CASE("staying awake is the inhibitor's, followed or not", "[services][power][daemons]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto daemons = r.daemons();
    CHECK_FALSE(daemons->snapshot().stay_awake);
    daemons->stay_awake(true);
    CHECK(daemons->snapshot().stay_awake);
}
