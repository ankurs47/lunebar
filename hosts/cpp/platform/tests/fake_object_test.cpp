#include "lunebar/fakes/fake_object.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/names.hpp"

#include "dbus_world.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::platform::dbus;
using lunebar::testing::World;

namespace {

constexpr auto kDaemon = "org.example.Daemon";
constexpr auto kDaemonPath = "/org/example/Daemon";
constexpr auto kDaemonXml = R"(<node>
  <interface name="org.example.Daemon">
    <method name="List"><arg type="s" direction="out"/></method>
    <method name="Mute"><arg type="b" direction="in"/></method>
    <property name="Level" type="u" access="readwrite"/>
  </interface>
</node>)";

Object daemon(std::string iface = kDaemon) {
    return {.name = kDaemon, .path = kDaemonPath, .iface = std::move(iface)};
}

std::string text_of(const Glib::VariantContainerBase& reply) {
    return reply.print().raw();
}

} // namespace

TEST_CASE("a scripted object answers what the test set and records the calls",
          "[platform][dbus][fakes]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    const auto server = w.bus->connect();
    NameOwner owner(server, kDaemon, [](bool) {});
    fakes::FakeObject object(server, kDaemonPath, kDaemonXml);
    object.reply("List", "('one',)");
    const auto client = w.bus->connect();
    const auto listed = w.wait(call(w.scheduler, client, daemon(), "List", {},
                                    CallMode::NoAutoStart, w.scope.stop_token()));
    REQUIRE(listed.value);
    CHECK(text_of(*listed.value) == "('one',)");
    const auto unset =
        w.wait(call(w.scheduler, client, daemon(), "Mute",
                    Glib::VariantContainerBase::create_tuple(Glib::Variant<bool>::create(true)),
                    CallMode::NoAutoStart, w.scope.stop_token()));
    REQUIRE(unset.value);
    CHECK(text_of(*unset.value) == "()");
    CHECK(object.calls() == std::vector<std::string>{"List ()", "Mute (true,)"});
}

TEST_CASE("a scripted property is read, written and announced", "[platform][dbus][fakes]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    const auto server = w.bus->connect();
    NameOwner owner(server, kDaemon, [](bool) {});
    fakes::FakeObject object(server, kDaemonPath, kDaemonXml);
    object.set_property("Level", "uint32 7", false);
    const auto client = w.bus->connect();
    const auto get = [&](const char* property) {
        return w.wait(call(w.scheduler, client, daemon("org.freedesktop.DBus.Properties"), "Get",
                           Glib::VariantContainerBase::create_tuple(
                               {Glib::Variant<Glib::ustring>::create(kDaemon),
                                Glib::Variant<Glib::ustring>::create(property)}),
                           CallMode::NoAutoStart, w.scope.stop_token()));
    };
    const auto read = get("Level");
    REQUIRE(read.value);
    CHECK(text_of(*read.value) == "(<uint32 7>,)");
    const auto set = w.wait(call(
        w.scheduler, client, daemon("org.freedesktop.DBus.Properties"), "Set",
        Glib::VariantContainerBase::create_tuple(
            {Glib::Variant<Glib::ustring>::create(kDaemon),
             Glib::Variant<Glib::ustring>::create("Level"),
             Glib::Variant<Glib::VariantBase>::create(Glib::Variant<std::uint32_t>::create(9))}),
        CallMode::NoAutoStart, w.scope.stop_token()));
    REQUIRE(set.value);
    CHECK(object.calls() == std::vector<std::string>{"set Level 9"});
    CHECK(text_of(*get("Level").value) == "(<uint32 9>,)");
}

TEST_CASE("a scripted object refuses what GLib refuses", "[platform][dbus][fakes]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    CHECK_THROWS(fakes::FakeObject(w.bus->connect(), kDaemonPath, "<node/>"));
    CHECK_THROWS(fakes::FakeObject(w.bus->connect(), kDaemonPath, "not xml"));
    fakes::FakeObject object(w.bus->connect(), kDaemonPath, kDaemonXml);
    CHECK_THROWS(object.reply("List", "('unclosed"));
    CHECK_THROWS_AS(object.reply("List", "'not a tuple'"), std::invalid_argument);
    CHECK_THROWS(object.set_property("Level", "(", false));
}

TEST_CASE("a scripted object can fail, hold a call and emit a signal", "[platform][dbus][fakes]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    const auto server = w.bus->connect();
    NameOwner owner(server, kDaemon, [](bool) {});
    fakes::FakeObject object(server, kDaemonPath, kDaemonXml);
    const auto client = w.bus->connect();
    const auto list = [&] {
        return call(w.scheduler, client, daemon(), "List", {}, CallMode::NoAutoStart,
                    w.scope.stop_token());
    };

    object.reply_error("List", "org.freedesktop.DBus.Error.AccessDenied", "not for you");
    const auto refused = w.wait(list());
    REQUIRE(refused.error);
    CHECK_THAT(refused.error->what(), Catch::Matchers::ContainsSubstring("not for you"));

    object.reply("List", "('one',)");
    object.hold("List");
    lunebar::testing::Outcome<Glib::VariantContainerBase> held;
    lunebar::testing::run(w.scope, held, list());
    CHECK_FALSE(w.loop.pump([&] { return held.done; }, std::chrono::milliseconds(100)));
    CHECK(object.calls().size() == 2);
    object.release("List");
    REQUIRE(w.loop.pump([&] { return held.done; }, std::chrono::seconds(5)));
    REQUIRE(held.error); // the error set above still answers it

    std::vector<std::string> seen;
    const auto subscription = client->signal_subscribe(
        [&](const Connection&, const Glib::ustring&, const Glib::ustring&, const Glib::ustring&,
            const Glib::ustring& signal, const Glib::VariantContainerBase& parameters) {
            seen.push_back(std::string(signal) + " " + parameters.print().raw());
        },
        kDaemon, kDaemon, "Changed", kDaemonPath);
    // The match rule reaches the bus after `signal_subscribe` returns, and a signal sent before
    // it is lost: send until one arrives.
    for (int attempt = 0; attempt < 50 && seen.empty(); ++attempt) {
        object.emit_signal("Changed", "(1,)");
        static_cast<void>(
            w.loop.pump([&] { return !seen.empty(); }, std::chrono::milliseconds(100)));
    }
    REQUIRE_FALSE(seen.empty());
    CHECK(seen.front() == "Changed (1,)");
    client->signal_unsubscribe(subscription);
}
