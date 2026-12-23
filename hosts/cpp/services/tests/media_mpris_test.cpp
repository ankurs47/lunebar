#include "lunebar/fakes/fake_object.hpp"
#include "lunebar/fakes/private_bus.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/services/media/mpris.hpp"

#include "../../platform/tests/test_context.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::services::media;
using lunebar::platform::dbus::Bus;

namespace {

constexpr auto kName = "org.mpris.MediaPlayer2.test";
constexpr auto kPath = "/org/mpris/MediaPlayer2";

constexpr auto kRootXml = R"(<node>
  <interface name="org.mpris.MediaPlayer2">
    <method name="Raise"/>
    <property name="Identity" type="s" access="read"/>
    <property name="CanRaise" type="b" access="read"/>
  </interface>
</node>)";
constexpr auto kPlayerXml = R"(<node>
  <interface name="org.mpris.MediaPlayer2.Player">
    <method name="Play"/>
    <method name="Pause"/>
    <method name="Next"/>
    <method name="SetPosition"><arg type="o" direction="in"/><arg type="x" direction="in"/></method>
    <property name="PlaybackStatus" type="s" access="read"/>
    <property name="Metadata" type="a{sv}" access="read"/>
    <property name="Volume" type="d" access="readwrite"/>
    <property name="Shuffle" type="b" access="readwrite"/>
    <property name="LoopStatus" type="s" access="readwrite"/>
    <property name="Position" type="x" access="read"/>
    <property name="Rate" type="d" access="read"/>
    <property name="CanPlay" type="b" access="read"/>
  </interface>
</node>)";

struct Running {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    std::optional<fakes::PrivateBus> bus = fakes::PrivateBus::start();

    // GIO frees a signal subscription's slot from an idle on the main context, after the
    // subscriber is gone: let it run before the test ends.
    ~Running() { loop.pump_for(std::chrono::milliseconds(20)); }
};

// A player named `kName`, playing a track 20 seconds in.
struct Daemon {
    explicit Daemon(const Glib::RefPtr<Gio::DBus::Connection>& server)
        : root(server, kPath, kRootXml), player(server, kPath, kPlayerXml),
          owner(server, kName, [](bool) {}) {
        root.set_property("Identity", "'Test Player'", false);
        root.set_property("CanRaise", "true", false);
        player.set_property("PlaybackStatus", "'Playing'", false);
        player.set_property(
            "Metadata",
            "{'xesam:title': <'Song'>, 'xesam:artist': <['A']>, "
            "'mpris:trackid': <objectpath '/track/1'>, 'mpris:length': <int64 200000000>}",
            false);
        player.set_property("Volume", "0.5", false);
        player.set_property("Shuffle", "false", false);
        player.set_property("LoopStatus", "'None'", false);
        player.set_property("Position", "int64 20000000", false);
        player.set_property("Rate", "1.0", false);
        player.set_property("CanPlay", "true", false);
    }

    fakes::FakeObject root;
    fakes::FakeObject player;
    platform::dbus::NameOwner owner;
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

TEST_CASE("following lists the players, and stopping frees their proxies",
          "[services][media][mpris]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    Daemon daemon(r.bus->connect());
    const auto mpris = Mpris::make(r.scheduler, Bus::given(r.bus->connect()));
    mpris->follow({.players = true});
    REQUIRE(r.loop.pump([&] { return !mpris->snapshot().players.empty(); }));
    const auto snapshot = mpris->snapshot();
    CHECK(snapshot.available);
    REQUIRE(snapshot.players.size() == 1);
    const auto& found = snapshot.players[0];
    CHECK(found.id == kName);
    CHECK(found.name == "Test Player");
    CHECK(found.status == "playing");
    CHECK(found.title == "Song");
    CHECK(found.artist == "A");
    CHECK(found.length == 200.0);
    CHECK(found.volume == 50.0);
    CHECK(found.can.raise);
    CHECK(snapshot.current == kName);
    CHECK_FALSE(found.position); // not followed

    gpointer proxy = mpris->player_proxy(kName)->gobj();
    g_object_add_weak_pointer(G_OBJECT(proxy), &proxy);
    mpris->follow({});
    r.loop.pump_for(std::chrono::milliseconds(50));
    CHECK(proxy == nullptr);
    CHECK_FALSE(mpris->following());
    CHECK(mpris->snapshot().players.size() == 1);
}

TEST_CASE("a request fails when the backend isn't followed", "[services][media][mpris]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto mpris = Mpris::make(r.scheduler, Bus::given(r.bus->connect()));
    CHECK_THAT(failure_of(mpris->send(Request::command_for("x", Command::Play)), r),
               Catch::Matchers::ContainsSubstring("aren't followed"));
}

TEST_CASE("requests call the player and set its properties", "[services][media][mpris]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    Daemon daemon(r.bus->connect());
    const auto mpris = Mpris::make(r.scheduler, Bus::given(r.bus->connect()));
    mpris->follow({.players = true});
    REQUIRE(r.loop.pump([&] { return !mpris->snapshot().players.empty(); }));

    CHECK(failure_of(mpris->send(Request::command_for(kName, Command::Pause)), r).empty());
    CHECK(called(daemon.player, "Pause"));
    CHECK(failure_of(mpris->send(Request::command_for(kName, Command::Raise)), r).empty());
    CHECK(called(daemon.root, "Raise"));
    CHECK(failure_of(mpris->send(Request::volume(kName, 70.0)), r).empty());
    CHECK(called(daemon.player, "set Volume"));
    CHECK(failure_of(mpris->send(Request::shuffle(kName, true)), r).empty());
    CHECK(failure_of(mpris->send(Request::repeat_mode(kName, "track")), r).empty());
    CHECK(called(daemon.player, "set LoopStatus"));
    CHECK(failure_of(mpris->send(Request::position(kName, 90.0)), r).empty());
    CHECK(called(daemon.player, "SetPosition"));
    CHECK(
        failure_of(mpris->send(Request::command_for("org.mpris.MediaPlayer2.gone", Command::Play)),
                   r) == "org.mpris.MediaPlayer2.gone isn't running");
}

TEST_CASE("positions are read while followed and dropped when not", "[services][media][mpris]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    Daemon daemon(r.bus->connect());
    const auto mpris = Mpris::make(r.scheduler, Bus::given(r.bus->connect()));
    mpris->follow({.players = true, .position = true});
    REQUIRE(r.loop.pump([&] {
        const auto snapshot = mpris->snapshot();
        return !snapshot.players.empty() && snapshot.players[0].position;
    }));
    CHECK(mpris->snapshot().players[0].position->seconds == 20.0);
    mpris->follow({.players = true, .position = false});
    REQUIRE(r.loop.pump([&] { return !mpris->snapshot().players[0].position; }));
}

TEST_CASE("a player that appears or goes is followed", "[services][media][mpris]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto server = r.bus->connect();
    const auto mpris = Mpris::make(r.scheduler, Bus::given(r.bus->connect()));
    mpris->follow({.players = true});
    REQUIRE(r.loop.pump([&] { return mpris->snapshot().available; }));
    CHECK(mpris->snapshot().players.empty());
    {
        Daemon daemon(server);
        REQUIRE(r.loop.pump([&] { return mpris->snapshot().players.size() == 1; }));
    }
    REQUIRE(r.loop.pump([&] { return mpris->snapshot().players.empty(); }));
}

TEST_CASE("a listed name that has no owner any more is not a player", "[services][media][mpris]") {
    Running r;
    if (!r.bus) {
        SKIP("no dbus-daemon");
    }
    const auto mpris = Mpris::make(r.scheduler, Bus::given(r.bus->connect()));
    mpris->follow({.players = true});
    REQUIRE(r.loop.pump([&] { return mpris->snapshot().available; }));
    // The name left while `ListNames` was out: its departure came before the listing said it was
    // there, so nothing is left to remove it.
    mpris->add_player("org.mpris.MediaPlayer2.gone");
    r.loop.pump_for(std::chrono::milliseconds(200));
    CHECK(mpris->snapshot().players.empty());
    CHECK(mpris->player_ids().empty());
}
