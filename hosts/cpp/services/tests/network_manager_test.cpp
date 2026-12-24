#include "lunebar/core/thread_pool.hpp"
#include "lunebar/fakes/fake_object.hpp"
#include "lunebar/fakes/private_bus.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/services/network/networkmanager.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include "../../platform/tests/test_context.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::services::network;
using lunebar::platform::dbus::Bus;

namespace {

constexpr auto kName = "org.freedesktop.NetworkManager";
constexpr auto kRoot = "/org/freedesktop/NetworkManager";
constexpr auto kSettings = "/org/freedesktop/NetworkManager/Settings";

constexpr auto kRootXml = R"(<node>
  <interface name="org.freedesktop.NetworkManager">
    <method name="DeactivateConnection"><arg type="o" direction="in"/></method>
    <property name="State" type="u" access="read"/>
    <property name="Connectivity" type="u" access="read"/>
    <property name="WirelessEnabled" type="b" access="readwrite"/>
    <property name="Devices" type="ao" access="read"/>
    <property name="ActiveConnections" type="ao" access="read"/>
    <property name="PrimaryConnection" type="o" access="read"/>
  </interface>
</node>)";
constexpr auto kSettingsXml = R"(<node>
  <interface name="org.freedesktop.NetworkManager.Settings">
    <property name="Connections" type="ao" access="read"/>
  </interface>
</node>)";

struct Running {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    core::ThreadPool pool{1};
    std::optional<fakes::PrivateBus> bus = fakes::PrivateBus::start();
};

// NetworkManager's two roots, empty: no devices, no profiles.
struct Daemon {
    explicit Daemon(const Glib::RefPtr<Gio::DBus::Connection>& server)
        : owner(server, kName, [](bool) {}), root(server, kRoot, kRootXml),
          settings(server, kSettings, kSettingsXml) {
        root.set_property("State", "uint32 70", false);
        root.set_property("Connectivity", "uint32 4", false);
        root.set_property("WirelessEnabled", "true", false);
        root.set_property("Devices", "@ao []", false);
        root.set_property("ActiveConnections", "@ao []", false);
        root.set_property("PrimaryConnection", "objectpath '/'", false);
        settings.set_property("Connections", "@ao []", false);
    }

    platform::dbus::NameOwner owner;
    fakes::FakeObject root;
    fakes::FakeObject settings;
};

std::string failure_of(core::Task<void> write, Running& r) {
    core::TaskScope scope;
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
        std::move(write), reason);
    r.loop.pump([&] { return *reason != "pending"; });
    return *reason;
}

} // namespace

TEST_CASE("a request fails when the backend isn't followed", "[services][network][manager]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto manager = NetworkManager::make(r.scheduler, r.pool, Bus::given(r.bus->connect()));
    CHECK_THAT(failure_of(manager->send(Request::scan()), r),
               Catch::Matchers::ContainsSubstring("isn't followed"));
}

TEST_CASE("following loads the model and stopping frees the proxies",
          "[services][network][manager]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    Daemon daemon(r.bus->connect());
    const auto manager = NetworkManager::make(r.scheduler, r.pool, Bus::given(r.bus->connect()));
    manager->follow({.state = true});
    REQUIRE(r.loop.pump([&] { return manager->loaded(); }));
    r.loop.pump_for(std::chrono::milliseconds(50));
    CHECK(manager->snapshot().available);
    CHECK(manager->snapshot().wifi_enabled);
    CHECK(manager->snapshot().state == "connected");

    gpointer root = manager->root_proxy()->gobj();
    g_object_add_weak_pointer(G_OBJECT(root), &root);
    manager->follow({});
    r.loop.pump_for(std::chrono::milliseconds(20));
    CHECK(root == nullptr);
    CHECK_FALSE(manager->following());
    CHECK(manager->snapshot().available);
}

TEST_CASE("a request waiting when the backend stops fails", "[services][network][manager]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto manager = NetworkManager::make(r.scheduler, r.pool, Bus::given(r.bus->connect()));
    manager->follow({.state = true});
    core::TaskScope scope;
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
        manager->send(Request::scan()), reason);
    manager->follow({});
    r.loop.pump([&] { return *reason != "pending"; });
    CHECK_THAT(*reason, Catch::Matchers::ContainsSubstring("stopped following"));
}

TEST_CASE("a burst of changes reconciles once", "[services][network][manager]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto manager = NetworkManager::make(r.scheduler, r.pool, Bus::given(r.bus->connect()));
    manager->refresh();
    manager->refresh();
    CHECK(manager->refresh_queued());
    r.loop.pump([&] { return !manager->refresh_queued(); });
    CHECK_FALSE(manager->refresh_queued());
}
