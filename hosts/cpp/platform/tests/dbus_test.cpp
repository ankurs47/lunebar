#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/dbus/proxy_set.hpp"
#include "lunebar/platform/dbus/watched_proxy.hpp"

#include "dbus_world.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>
#include <vector>

using namespace lunebar;
using namespace lunebar::platform::dbus;
using namespace std::chrono_literals;
using fakes::kName;
using fakes::kPath;

namespace {

using testing::test_object;
using testing::World;

Glib::VariantContainerBase ints(std::int32_t a, std::int32_t b) {
    return Glib::VariantContainerBase::create_tuple(
        {Glib::Variant<std::int32_t>::create(a), Glib::Variant<std::int32_t>::create(b)});
}

std::int32_t first_int(const Glib::VariantContainerBase& reply) {
    Glib::Variant<std::int32_t> value;
    reply.get_child(value, 0);
    return value.get();
}

} // namespace

TEST_CASE("only the system and session buses exist", "[platform][dbus]") {
    const Buses buses;
    CHECK(buses.bus("system"));
    CHECK(buses.bus("session"));
    const auto unknown = buses.bus("other");
    REQUIRE_FALSE(unknown);
    CHECK(unknown.error() == "no bus named other");
}

TEST_CASE("the private bus stands in for both", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    Buses buses;
    const auto private_connection = w.bus->connect();
    buses.use_private(private_connection);
    for (const auto* name : {"system", "session"}) {
        const auto connected = w.wait(buses.bus(name)->connect(w.scheduler, w.scope.stop_token()));
        REQUIRE(connected.value);
        CHECK(connected.value->get() == private_connection.get());
    }
}

TEST_CASE("a cancelled owner ends the connecting", "[platform][dbus]") {
    World w;
    std::stop_source stop;
    stop.request_stop();
    const auto connected = w.wait(Bus::session().connect(w.scheduler, stop.get_token()));
    REQUIRE(connected.error);
    CHECK(connected.error->kind() == core::ErrorKind::Cancelled);
}

TEST_CASE("a call answers with the reply or the remote error", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    fakes::FakeService service(w.bus->connect());
    service.own_name(true);
    const auto client = w.bus->connect();
    const auto sum = w.wait(call(w.scheduler, client, test_object(), "Add", ints(2, 3),
                                 CallMode::NoAutoStart, w.scope.stop_token()));
    REQUIRE(sum.value);
    CHECK(first_int(*sum.value) == 5);
    const auto failed = w.wait(call(w.scheduler, client, test_object(), "Fail", {},
                                    CallMode::Interactive, w.scope.stop_token()));
    REQUIRE(failed.error);
    CHECK(std::string(failed.error->what()) == "it failed"); // no `GDBus.Error:` prefix
}

TEST_CASE("the fake service answers as the notification daemon it is told to be",
          "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    fakes::FakeService service(w.bus->connect());
    service.own_name(true);
    service.set_server("swaync");
    const auto info =
        w.wait(call(w.scheduler, w.bus->connect(), test_object(), "GetServerInformation", {},
                    CallMode::NoAutoStart, w.scope.stop_token()));
    REQUIRE(info.value);
    Glib::Variant<Glib::ustring> name;
    info.value->get_child(name, 0);
    CHECK(name.get() == "swaync");
}

TEST_CASE("a name without an owner is not started, unless asked", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    const auto client = w.bus->connect();
    const auto plain = w.wait(call(w.scheduler, client, test_object(), "Add", ints(1, 1),
                                   CallMode::NoAutoStart, w.scope.stop_token()));
    REQUIRE(plain.error);
    CHECK_THAT(std::string(plain.error->what()), Catch::Matchers::ContainsSubstring("not"));
    const auto starting = w.wait(call(w.scheduler, client, test_object(), "Add", ints(1, 1),
                                      CallMode::Starting, w.scope.stop_token()));
    REQUIRE(starting.error);
    CHECK_THAT(std::string(starting.error->what()),
               Catch::Matchers::ContainsSubstring("not provided by any .service files"));
}

TEST_CASE("a proxy has the properties and the call timeout", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    fakes::FakeService service(w.bus->connect());
    service.own_name(true);
    service.set_count(3);
    const auto made = w.wait(
        make_proxy(w.scheduler, Bus::given(w.bus->connect()), test_object(), w.scope.stop_token()));
    REQUIRE(made.value);
    const auto& proxy = *made.value;
    const auto count = cached_property(*proxy, "Count");
    REQUIRE(count);
    CHECK(Glib::VariantBase::cast_dynamic<Glib::Variant<std::uint32_t>>(count).get() == 3);
    CHECK(proxy->get_default_timeout() == 5000);
    CHECK((proxy->get_flags() & Gio::DBus::ProxyFlags::DO_NOT_AUTO_START) ==
          Gio::DBus::ProxyFlags::DO_NOT_AUTO_START);
}

TEST_CASE("a name without an owner gives an empty proxy", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    const auto made = w.wait(
        make_proxy(w.scheduler, Bus::given(w.bus->connect()), test_object(), w.scope.stop_token()));
    REQUIRE(made.value);
    CHECK((*made.value)->get_name_owner().empty());
    CHECK((*made.value)->get_cached_property_names().empty());
}

TEST_CASE("a call on a proxy goes to its object", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    fakes::FakeService service(w.bus->connect());
    service.own_name(true);
    const auto made = w.wait(
        make_proxy(w.scheduler, Bus::given(w.bus->connect()), test_object(), w.scope.stop_token()));
    REQUIRE(made.value);
    const auto sum =
        w.wait(call_on(w.scheduler, *made.value, "Add", ints(4, 5), w.scope.stop_token()));
    REQUIRE(sum.value);
    CHECK(first_int(*sum.value) == 9);
}

TEST_CASE("a cancelled owner ends the making of a proxy", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    std::stop_source stop;
    stop.request_stop();
    const auto made = w.wait(
        make_proxy(w.scheduler, Bus::given(w.bus->connect()), test_object(), stop.get_token()));
    REQUIRE(made.error);
    CHECK(made.error->kind() == core::ErrorKind::Cancelled);
}

TEST_CASE("a name watch reports the owner, then none, and stops when dropped", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    const auto service_connection = w.bus->connect();
    fakes::FakeService service(service_connection);
    std::vector<std::optional<std::string>> seen;
    std::optional<NameWatch> watch;
    watch.emplace(w.bus->connect(), kName, [&seen](std::optional<std::string_view> owner) {
        seen.push_back(owner ? std::optional<std::string>(*owner) : std::nullopt);
    });
    service.own_name(true);
    const std::optional<std::string> unique = service_connection->get_unique_name().raw();
    REQUIRE(w.loop.pump([&] { return !seen.empty() && seen.back() == unique; }));
    service.own_name(false);
    REQUIRE(w.loop.pump([&] { return seen.back() == std::nullopt; }));
    watch.reset();
    const auto reports = seen.size();
    service.own_name(true);
    w.loop.pump_for(50ms);
    CHECK(seen.size() == reports); // nothing after the drop
}

TEST_CASE("a namespace watch lists the names there are and follows them", "[platform][dbus]") {
    World w;
    const auto service_connection = w.bus->connect();
    fakes::FakeService service(service_connection);
    service.own_name(true);
    std::vector<std::string> seen;
    bool listed = false;
    std::optional<NamespaceWatch> watch;
    watch.emplace(
        w.scheduler, w.bus->connect(), "org.lunebar",
        [&seen](std::string_view name, bool had_owner, bool has_owner) {
            seen.push_back(std::format("{} {} {}", name, had_owner, has_owner));
        },
        [&listed] { listed = true; });
    REQUIRE(w.loop.pump([&] { return listed; }));
    CHECK(seen == std::vector<std::string>{std::format("{} false true", kName)});

    service.own_name(false);
    REQUIRE(w.loop.pump([&] { return seen.size() == 2; }));
    CHECK(seen[1] == std::format("{} true false", kName));
    service.own_name(true);
    REQUIRE(w.loop.pump([&] { return seen.size() == 3; }));
    CHECK(seen[2] == std::format("{} false true", kName));

    watch.reset();
    service.own_name(false);
    w.loop.pump_for(50ms);
    CHECK(seen.size() == 3); // nothing after the drop
}

namespace {

/// A bus nobody listens at.
Bus nowhere() {
    return Bus::at("unix:path=/nonexistent/lunebar-test-bus");
}

} // namespace

TEST_CASE("a watch on a bus that cannot be reached reports no owner once", "[platform][dbus]") {
    World w;
    int reports = 0;
    const auto watch = NameWatch::on_bus(w.scheduler, nowhere(), kName,
                                         [&reports](std::optional<std::string_view> owner) {
                                             CHECK_FALSE(owner);
                                             ++reports;
                                         });
    REQUIRE(w.loop.pump([&] { return reports > 0; }));
    w.loop.pump_for(50ms);
    CHECK(reports == 1);
}

TEST_CASE("a report may drop the watch that made it", "[platform][dbus]") {
    World w;
    std::optional<NameWatch> watch;
    bool reported = false;
    watch = NameWatch::on_bus(w.scheduler, nowhere(), kName, [&](std::optional<std::string_view>) {
        reported = true;
        watch.reset();
    });
    REQUIRE(w.loop.pump([&] { return reported; }));
    CHECK_FALSE(watch);
}

TEST_CASE("a watch dropped while connecting reports nothing", "[platform][dbus]") {
    World w;
    int reports = 0;
    {
        const auto watch =
            NameWatch::on_bus(w.scheduler, nowhere(), kName,
                              [&reports](std::optional<std::string_view>) { ++reports; });
    }
    w.loop.pump_for(100ms);
    CHECK(reports == 0);
}

TEST_CASE("a bus is copied into its connecting", "[platform][dbus]") {
    World w;
    auto task = nowhere().connect(w.scheduler, w.scope.stop_token()); // the temporary is gone
    const auto connected = w.wait(std::move(task));
    CHECK(connected.error);
}

TEST_CASE("the second asker for a name is told no, and gets it once the first drops",
          "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    std::optional<bool> first_held;
    std::optional<bool> second_held;
    std::optional<NameOwner> first;
    first.emplace(w.bus->connect(), "org.lunebar.Owned", [&](bool held) { first_held = held; });
    REQUIRE(w.loop.pump([&] { return first_held == true; }));
    const NameOwner second(w.bus->connect(), "org.lunebar.Owned",
                           [&](bool held) { second_held = held; });
    REQUIRE(w.loop.pump([&] { return second_held == false; }));
    first.reset();
    REQUIRE(w.loop.pump([&] { return second_held == true; }));
}

TEST_CASE("a watched proxy calls back until dropped, and lets the proxy go", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    fakes::FakeService service(w.bus->connect());
    service.own_name(true);
    const auto client = Bus::given(w.bus->connect());
    auto proxy = w.wait(make_proxy(w.scheduler, client, test_object(), w.scope.stop_token()));
    REQUIRE(proxy.value);
    std::vector<std::string> seen;
    std::optional<WatchedProxy> watched;
    watched.emplace(
        std::move(WatchedProxy(*proxy.value)
                      .on_properties_changed([&seen] { seen.emplace_back("properties"); })
                      .on_owner_changed([&seen](bool owned) {
                          seen.emplace_back(owned ? "owner true" : "owner false");
                      })
                      .on_signal([&seen](std::string_view name, const Glib::VariantContainerBase&) {
                          seen.push_back("signal " + std::string(name));
                      })));
    service.set_count(1);
    const auto ping =
        Glib::VariantContainerBase::create_tuple(Glib::Variant<Glib::ustring>::create("hi"));
    (void)w.wait(call_on(w.scheduler, *proxy.value, "Emit", ping, w.scope.stop_token()));
    service.own_name(false);
    REQUIRE(w.loop.pump([&] {
        const auto has = [&](const char* text) { return std::ranges::contains(seen, text); };
        return has("properties") && has("signal Ping") && has("owner false");
    }));

    // Nothing keeps the proxy once the handlers and the owner let go.
    gpointer weak = proxy.value->get()->gobj();
    g_object_add_weak_pointer(G_OBJECT(weak), &weak);
    watched.reset();
    proxy.value.reset();
    CHECK(weak == nullptr);
    const auto reports = seen.size();
    service.own_name(true);
    w.loop.pump_for(50ms);
    CHECK(seen.size() == reports); // nothing after the drop
}

TEST_CASE("a proxy set follows the paths wanted and no others", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    fakes::FakeService service(w.bus->connect());
    service.own_name(true);
    int changes = 0;
    const auto set = ProxySet::make(w.scheduler, Bus::given(w.bus->connect()), fakes::kName,
                                    fakes::kName, [&changes] { ++changes; });
    set->sync({fakes::kPath, "/org/lunebar/Absent"});
    REQUIRE(w.loop.pump([&] { return set->settled(); }));
    CHECK(set->paths().contains(fakes::kPath));
    CHECK(set->get(fakes::kPath));
    CHECK(changes >= 1);

    gpointer weak = set->get(fakes::kPath)->gobj();
    g_object_add_weak_pointer(G_OBJECT(weak), &weak);
    set->sync({});
    CHECK(set->paths().empty());
    CHECK(weak == nullptr);
}

TEST_CASE("a proxy set cleared while making stops making", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    int changes = 0;
    const auto set = ProxySet::make(w.scheduler, Bus::given(w.bus->connect()), fakes::kName,
                                    fakes::kName, [&changes] { ++changes; });
    set->sync({fakes::kPath});
    CHECK_FALSE(set->settled());
    set->clear();
    CHECK(set->settled());
    w.loop.pump_for(100ms);
    CHECK(changes == 0);
    CHECK(set->paths().empty());
}
