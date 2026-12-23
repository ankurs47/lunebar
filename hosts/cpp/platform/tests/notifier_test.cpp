#include "lunebar/fakes/fake_object.hpp"
#include "lunebar/fakes/private_bus.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/dbus/notifier.hpp"
#include "lunebar/platform/glib_scheduler.hpp"

#include "test_context.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <optional>

using namespace lunebar;
using namespace std::chrono_literals;
using platform::dbus::Bus;
using platform::dbus::DesktopNotifier;

namespace {

// What the daemon declares as the replies of `GetCapabilities` and `Notify`: a test declares
// another type, so that GDBus lets a reply of the wrong type through to the notifier's own check.
std::string daemon_xml(const std::string& capabilities = "as", const std::string& id = "u") {
    return R"(<node>
  <interface name="org.freedesktop.Notifications">
    <method name="GetCapabilities"><arg type=")" +
           capabilities + R"(" direction="out"/></method>
    <method name="Notify">
      <arg type="s" direction="in"/><arg type="u" direction="in"/><arg type="s" direction="in"/>
      <arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="as" direction="in"/>
      <arg type="a{sv}" direction="in"/><arg type="i" direction="in"/>
      <arg type=")" +
           id + R"(" direction="out"/>
    </method>
    <method name="CloseNotification"><arg type="u" direction="in"/></method>
  </interface>
</node>)";
}

struct Running {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    std::optional<fakes::PrivateBus> bus = fakes::PrivateBus::start();

    // GIO frees a call's slot from an idle on the main context: let it run before the end.
    ~Running() { loop.pump_for(20ms); }
};

// The notification daemon: it has the well-known name and the three methods.
struct Daemon {
    explicit Daemon(const platform::dbus::Connection& server, const std::string& xml = daemon_xml())
        : object(server, "/org/freedesktop/Notifications", xml),
          owner(server, "org.freedesktop.Notifications", [](bool) {}) {
        object.reply("Notify", "(uint32 7,)");
    }

    [[nodiscard]] bool called(const std::string& what) const {
        const auto calls = object.calls();
        return std::ranges::any_of(calls, [&](const auto& call) { return call.contains(what); });
    }

    fakes::FakeObject object;
    platform::dbus::NameOwner owner;
};

} // namespace

TEST_CASE("a notification is sent, escaped for a daemon with markup, and then closed",
          "[platform][notifier]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    Daemon daemon(r.bus->connect());
    daemon.object.reply("GetCapabilities", "(['body-markup'],)");
    DesktopNotifier notifier(r.scheduler, Bus::given(r.bus->connect()));
    std::optional<std::uint32_t> id;
    notifier.show(3, "Summary", "a < b", [&](std::uint32_t shown) { id = shown; });
    REQUIRE(r.loop.pump([&] { return id.has_value(); }, 5s));
    CHECK(*id == 7);
    CHECK(
        daemon.called("Notify ('lunebar', 3, 'dialog-error', 'Summary', 'a &lt; b', [], {}, -1)"));

    notifier.close(7);
    REQUIRE(r.loop.pump([&] { return daemon.called("CloseNotification (7"); }, 5s));
}

TEST_CASE("a body stays as it is for a daemon without markup", "[platform][notifier]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    Daemon daemon(r.bus->connect());
    daemon.object.reply("GetCapabilities", "(['actions'],)");
    DesktopNotifier notifier(r.scheduler, Bus::given(r.bus->connect()));
    std::optional<std::uint32_t> id;
    notifier.show(0, "Summary", "a < b", [&](std::uint32_t shown) { id = shown; });
    REQUIRE(r.loop.pump([&] { return id.has_value(); }, 5s));
    CHECK(daemon.called("'Summary', 'a < b'"));
}

TEST_CASE("a daemon's reply of another type is a notification that wasn't shown",
          "[platform][notifier]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto shown_with = [&](const std::string& xml, const std::string& capabilities,
                                const std::string& notify) {
        Daemon daemon(r.bus->connect(), xml);
        daemon.object.reply("GetCapabilities", capabilities);
        daemon.object.reply("Notify", notify);
        DesktopNotifier notifier(r.scheduler, Bus::given(r.bus->connect()));
        std::optional<std::uint32_t> id;
        notifier.show(0, "Summary", "body", [&](std::uint32_t shown) { id = shown; });
        REQUIRE(r.loop.pump([&] { return id.has_value(); }, 5s));
        return *id;
    };
    CHECK(shown_with(daemon_xml("s"), "('not a list',)", "(uint32 7,)") == 0);
    CHECK(shown_with(daemon_xml("as", "s"), "(['actions'],)", "('not an id',)") == 0);
}

TEST_CASE("no daemon is a notification that wasn't shown", "[platform][notifier]") {
    Running r;
    DesktopNotifier notifier(r.scheduler, Bus::at("unix:path=/nonexistent/bus"));
    std::optional<std::uint32_t> id;
    notifier.show(0, "Summary", "body", [&](std::uint32_t shown) { id = shown; });
    REQUIRE(r.loop.pump([&] { return id.has_value(); }, 5s));
    CHECK(*id == 0);
}
