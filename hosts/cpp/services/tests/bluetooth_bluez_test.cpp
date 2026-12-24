#include "lunebar/fakes/fake_object.hpp"
#include "lunebar/fakes/private_bus.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/services/bluetooth/bluez.hpp"

#include "../../platform/tests/test_context.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::services::bluetooth;
using lunebar::platform::dbus::Bus;

namespace {

constexpr auto kName = "org.bluez";
constexpr auto kAdapter = "/org/bluez/hci0";
constexpr auto kPods = "/org/bluez/hci0/dev_00_11_22_33_44_55";

constexpr auto kManagerXml = R"(<node>
  <interface name="org.freedesktop.DBus.ObjectManager">
    <method name="GetManagedObjects"><arg type="a{oa{sa{sv}}}" direction="out"/></method>
  </interface>
</node>)";
constexpr auto kAdapterXml = R"(<node>
  <interface name="org.bluez.Adapter1">
    <method name="StartDiscovery"/>
    <method name="StopDiscovery"/>
    <method name="RemoveDevice"><arg type="o" direction="in"/></method>
    <property name="Powered" type="b" access="readwrite"/>
    <property name="Discovering" type="b" access="read"/>
  </interface>
</node>)";
constexpr auto kDeviceXml = R"(<node>
  <interface name="org.bluez.Device1">
    <method name="Connect"/>
    <method name="Disconnect"/>
    <method name="Pair"/>
    <property name="Address" type="s" access="read"/>
    <property name="Alias" type="s" access="read"/>
    <property name="Name" type="s" access="read"/>
    <property name="Adapter" type="o" access="read"/>
    <property name="Paired" type="b" access="read"/>
    <property name="Connected" type="b" access="read"/>
    <property name="Trusted" type="b" access="readwrite"/>
  </interface>
</node>)";

constexpr auto kManaged = R"(({
  objectpath '/org/bluez/hci0': {'org.bluez.Adapter1': {'Powered': <true>, 'Discovering': <false>}},
  objectpath '/org/bluez/hci0/dev_00_11_22_33_44_55': {'org.bluez.Device1': {
    'Address': <'00:11:22:33:44:55'>, 'Alias': <'Pods'>, 'Name': <'Pods'>,
    'Adapter': <objectpath '/org/bluez/hci0'>, 'Paired': <true>, 'Connected': <false>,
    'Trusted': <false>}}},))";

struct Running {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    std::optional<fakes::PrivateBus> bus = fakes::PrivateBus::start();
};

// BlueZ with one adapter and one paired device.
struct Daemon {
    explicit Daemon(const Glib::RefPtr<Gio::DBus::Connection>& server)
        : owner(server, kName, [](bool) {}), manager(server, "/", kManagerXml),
          adapter(server, kAdapter, kAdapterXml), pods(server, kPods, kDeviceXml) {
        manager.reply("GetManagedObjects", kManaged);
        adapter.set_property("Powered", "true", false);
        adapter.set_property("Discovering", "false", false);
        pods.set_property("Address", "'00:11:22:33:44:55'", false);
        pods.set_property("Trusted", "false", false);
    }

    platform::dbus::NameOwner owner;
    fakes::FakeObject manager;
    fakes::FakeObject adapter;
    fakes::FakeObject pods;
};

bool called(const fakes::FakeObject& object, const std::string& what) {
    const auto calls = object.calls();
    return std::ranges::find_if(calls, [&](const auto& call) { return call.starts_with(what); }) !=
           calls.end();
}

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

TEST_CASE("following lists the adapter and its devices, and stopping frees the client",
          "[services][bluetooth][bluez]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    Daemon daemon(r.bus->connect());
    const auto bluez = Bluez::make(r.scheduler, Bus::given(r.bus->connect()));
    bluez->follow({.devices = true});
    REQUIRE(r.loop.pump([&] { return bluez->snapshot().available; }));
    const auto snapshot = bluez->snapshot();
    CHECK(snapshot.powered);
    REQUIRE(snapshot.devices.size() == 1);
    CHECK(snapshot.devices[0].id == "00:11:22:33:44:55");
    CHECK(snapshot.devices[0].name == "Pods");
    CHECK(snapshot.devices[0].paired);

    gpointer client = bluez->client()->gobj();
    g_object_add_weak_pointer(G_OBJECT(client), &client);
    bluez->follow({});
    r.loop.pump_for(std::chrono::milliseconds(50));
    CHECK(client == nullptr);
    CHECK_FALSE(bluez->following());
    CHECK(bluez->snapshot().available);
}

TEST_CASE("a request fails when the backend isn't followed", "[services][bluetooth][bluez]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto bluez = Bluez::make(r.scheduler, Bus::given(r.bus->connect()));
    CHECK_THAT(failure_of(bluez->send(Request::connect("x")), r),
               Catch::Matchers::ContainsSubstring("isn't reachable"));
}

TEST_CASE("requests call the device and the adapter", "[services][bluetooth][bluez]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    Daemon daemon(r.bus->connect());
    const auto bluez = Bluez::make(r.scheduler, Bus::given(r.bus->connect()));
    bluez->follow({.devices = true});
    REQUIRE(r.loop.pump([&] { return bluez->snapshot().available; }));
    const std::string address = "00:11:22:33:44:55";

    CHECK(failure_of(bluez->send(Request::connect(address)), r).empty());
    CHECK(called(daemon.pods, "Connect"));
    CHECK(failure_of(bluez->send(Request::disconnect(address)), r).empty());
    CHECK(called(daemon.pods, "Disconnect"));
    CHECK(failure_of(bluez->send(Request::pair(address)), r).empty());
    CHECK(called(daemon.pods, "Pair"));
    CHECK(called(daemon.pods, "set Trusted"));
    CHECK(failure_of(bluez->send(Request::set_trusted(address, true)), r).empty());
    CHECK(failure_of(bluez->send(Request::set_powered(false)), r).empty());
    CHECK(called(daemon.adapter, "set Powered"));
    CHECK(failure_of(bluez->send(Request::forget(address)), r).empty());
    CHECK(called(daemon.adapter, "RemoveDevice"));
    CHECK(failure_of(bluez->send(Request::connect("nobody")), r) == "no such device");
}

TEST_CASE("discovery runs while held and ends when let go", "[services][bluetooth][bluez]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    Daemon daemon(r.bus->connect());
    const auto bluez = Bluez::make(r.scheduler, Bus::given(r.bus->connect()));
    bluez->follow({.devices = true, .discovery = true});
    REQUIRE(r.loop.pump([&] { return called(daemon.adapter, "StartDiscovery"); }));
    bluez->follow({.devices = true, .discovery = false});
    REQUIRE(r.loop.pump([&] { return called(daemon.adapter, "StopDiscovery"); }));
}

TEST_CASE("a request waiting when the backend stops fails", "[services][bluetooth][bluez]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto bluez = Bluez::make(r.scheduler, Bus::given(r.bus->connect()));
    bluez->follow({.devices = true});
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
        bluez->send(Request::connect("x")), reason);
    bluez->follow({});
    r.loop.pump([&] { return *reason != "pending"; });
    CHECK_THAT(*reason, Catch::Matchers::ContainsSubstring("isn't reachable"));
}
