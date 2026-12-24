#include "lunebar/fakes/fake_object.hpp"
#include "lunebar/fakes/private_bus.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/services/battery/upower.hpp"

#include "../../platform/tests/test_context.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::battery;
using lunebar::platform::dbus::Bus;

namespace {

constexpr auto kName = "org.freedesktop.UPower";
constexpr auto kRoot = "/org/freedesktop/UPower";
constexpr auto kDisplay = "/org/freedesktop/UPower/devices/DisplayDevice";
constexpr auto kMouse = "/org/freedesktop/UPower/devices/mouse";

constexpr auto kRootXml = R"(<node>
  <interface name="org.freedesktop.UPower">
    <method name="EnumerateDevices"><arg type="ao" direction="out"/></method>
    <property name="OnBattery" type="b" access="read"/>
  </interface>
</node>)";
constexpr auto kDeviceXml = R"(<node>
  <interface name="org.freedesktop.UPower.Device">
    <property name="Type" type="u" access="read"/>
    <property name="IsPresent" type="b" access="read"/>
    <property name="Percentage" type="d" access="read"/>
    <property name="State" type="u" access="read"/>
  </interface>
</node>)";

struct Running {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    std::optional<fakes::PrivateBus> bus = fakes::PrivateBus::start();
};

void describe(fakes::FakeObject& device, const char* type, const char* percent, const char* state) {
    device.set_property("Type", type, false);
    device.set_property("IsPresent", "true", false);
    device.set_property("Percentage", percent, false);
    device.set_property("State", state, false);
}

} // namespace

TEST_CASE("stopping frees the proxies and keeps the snapshot", "[services][battery][upower]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto upower = UPower::make(r.scheduler, Bus::given(r.bus->connect()));
    upower->follow(true);
    REQUIRE(r.loop.pump([&] { return upower->ready(); }));
    CHECK(upower->snapshot() == Snapshot{});

    gpointer root = upower->root_proxy()->gobj();
    gpointer display = upower->devices()->get(kDisplay)->gobj();
    g_object_add_weak_pointer(G_OBJECT(root), &root);
    g_object_add_weak_pointer(G_OBJECT(display), &display);
    upower->follow(false);
    r.loop.pump_for(std::chrono::milliseconds(20));
    CHECK(root == nullptr);
    CHECK(display == nullptr);
    CHECK(upower->devices()->paths().empty());
}

TEST_CASE("the display device and the listed devices make the snapshot",
          "[services][battery][upower]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto server = r.bus->connect();
    platform::dbus::NameOwner owner(server, kName, [](bool) {});
    fakes::FakeObject root(server, kRoot, kRootXml);
    root.reply("EnumerateDevices", "([objectpath '/org/freedesktop/UPower/devices/mouse'],)");
    root.set_property("OnBattery", "true", false);
    fakes::FakeObject display(server, kDisplay, kDeviceXml);
    describe(display, "uint32 2", "54.0", "uint32 2");
    fakes::FakeObject mouse(server, kMouse, kDeviceXml);
    describe(mouse, "uint32 5", "80.0", "uint32 1");

    const auto upower = UPower::make(r.scheduler, Bus::given(r.bus->connect()));
    upower->follow(true);
    REQUIRE(r.loop.pump([&] {
        const auto snapshot = upower->snapshot();
        return snapshot.display && snapshot.devices.size() == 1;
    }));
    const auto snapshot = upower->snapshot();
    CHECK(snapshot.on_battery);
    CHECK(snapshot.display->kind == "battery");
    CHECK(snapshot.display->percent == 54.0);
    CHECK(snapshot.display->state == "discharging");
    CHECK(snapshot.devices[0].id == kMouse);
    CHECK(snapshot.devices[0].kind == "mouse");
    CHECK(snapshot.devices[0].state == "charging");
}

TEST_CASE("an empty device list still gives the snapshot its first values",
          "[services][battery][upower]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto server = r.bus->connect();
    platform::dbus::NameOwner owner(server, kName, [](bool) {});
    fakes::FakeObject root(server, kRoot, kRootXml);
    root.reply("EnumerateDevices", "(@ao [],)");
    root.set_property("OnBattery", "true", false);
    fakes::FakeObject display(server, kDisplay, kDeviceXml);
    describe(display, "uint32 2", "54.0", "uint32 2");

    const auto upower = UPower::make(r.scheduler, Bus::given(r.bus->connect()));
    upower->follow(true);
    REQUIRE(r.loop.pump([&] { return upower->snapshot().display.has_value(); }));
    CHECK(upower->snapshot().on_battery);
    CHECK(upower->snapshot().devices.empty());
}
