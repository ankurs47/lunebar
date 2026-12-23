#include "lunebar/platform/dbus/introspection.hpp"
#include "lunebar/platform/dbus/json_proxy.hpp"
#include "lunebar/platform/dbus/objects.hpp"
#include "lunebar/platform/dbus/properties.hpp"

#include "dbus_world.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>
#include <vector>

using namespace lunebar;
using namespace lunebar::platform::dbus;
using namespace std::chrono_literals;
using testing::finished;
using testing::test_object;
using testing::World;

namespace {

constexpr auto kXml = R"(<node>
  <interface name="org.other"><method name="Add"/></interface>
  <interface name="org.test">
    <method name="Add">
      <arg name="a" type="i" direction="in"/><arg type="i"/><arg type="x" direction="out"/>
    </method>
    <method name="Ping"/>
    <signal name="Changed"><arg type="s"/></signal>
    <property name="Count" type="u" access="readwrite"/>
    <property name="Name" type="s" access="read"/>
  </interface>
  <node name="child"/>
</node>)";

struct Opened {
    std::unique_ptr<JsonProxy> proxy;
    std::vector<Json> properties;
    std::vector<std::pair<std::string, Json>> signals;
};

} // namespace

TEST_CASE("an interface gives the inputs and the properties it declares", "[platform][dbus]") {
    const auto parsed = Interface::parse(kXml, "org.test");
    REQUIRE(parsed);
    REQUIRE(*parsed);
    const auto& interface = **parsed;
    REQUIRE(interface.inputs("Add"));
    CHECK(*interface.inputs("Add") == std::vector<std::string>{"i", "i"});
    REQUIRE(interface.inputs("Ping"));
    CHECK(interface.inputs("Ping")->empty());
    CHECK(interface.inputs("Changed") == nullptr);
    REQUIRE(interface.property("Count"));
    CHECK(interface.property("Count")->signature == "u");
    CHECK(interface.property("Count")->writable);
    CHECK_FALSE(interface.property("Name")->writable);
    CHECK(interface.property("Other") == nullptr);
}

TEST_CASE("an interface that is not there is none, and bad XML is an error", "[platform][dbus]") {
    const auto missing = Interface::parse(kXml, "org.none");
    REQUIRE(missing);
    CHECK_FALSE(*missing);
    const auto broken = Interface::parse("<node><", "org.test");
    REQUIRE_FALSE(broken);
    CHECK_THAT(broken.error(), Catch::Matchers::StartsWith("bad introspection XML"));
}

TEST_CASE("a self-closing interface is empty", "[platform][dbus]") {
    const auto parsed = Interface::parse(
        R"(<node><interface name="org.test"/><interface name="org.x"><method name="Add"/></interface></node>)",
        "org.test");
    REQUIRE(parsed);
    REQUIRE(*parsed);
    CHECK((*parsed)->inputs("Add") == nullptr);
}

TEST_CASE("a property is set boxed once and read unboxed", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    testing::FakeService service(w.bus->connect());
    service.own_name(true);
    const auto made = w.wait(
        make_proxy(w.scheduler, Bus::given(w.bus->connect()), test_object(), w.scope.stop_token()));
    REQUIRE(made.value);
    const auto& proxy = *made.value;
    const auto set = w.wait(
        finished(set_property(w.scheduler, proxy, "Count", Glib::Variant<std::uint32_t>::create(7),
                              w.scope.stop_token())));
    CHECK(set.value);
    const auto read = w.wait(get_property(w.scheduler, proxy, "Count", w.scope.stop_token()));
    REQUIRE(read.value);
    CHECK(Glib::VariantBase::cast_dynamic<Glib::Variant<std::uint32_t>>(*read.value).get() == 7);
    // The value is boxed by the call: one more variant is the wrong type.
    const auto twice = w.wait(finished(set_property(
        w.scheduler, proxy, "Count",
        Glib::Variant<Glib::VariantBase>::create(Glib::Variant<std::uint32_t>::create(7)),
        w.scope.stop_token())));
    REQUIRE(twice.error);
    CHECK_THAT(std::string(twice.error->what()),
               Catch::Matchers::ContainsSubstring("Expected type"));
    CHECK_THAT(std::string(twice.error->what()), !Catch::Matchers::StartsWith("GDBus.Error"));
}

namespace {

struct Proxied {
    World w;
    std::optional<testing::FakeService> service;
    Opened opened;

    Proxied() {
        if (!w.bus) {
            return;
        }
        service.emplace(w.bus->connect());
        service->own_name(true);
        auto made = w.wait(JsonProxy::open(
            w.scheduler, w.bus->connect(), test_object(),
            [this](const Json& all) { opened.properties.push_back(all); },
            [this](std::string_view name, const Json& args) {
                opened.signals.emplace_back(std::string(name), args);
            },
            w.scope.stop_token()));
        REQUIRE(made.value);
        opened.proxy = std::move(*made.value);
    }
};

} // namespace

TEST_CASE("a proxy tells its properties and what changed", "[platform][dbus]") {
    Proxied p;
    if (!p.w.bus) {
        SKIP("no dbus-daemon");
    }
    CHECK(p.opened.proxy->properties() == Json::parse(R"({"Count":0,"Name":"test"})"));
    p.service->set_count(5);
    REQUIRE(p.w.loop.pump([&] { return !p.opened.properties.empty(); }));
    CHECK(p.opened.properties.back()["Count"] == 5);
}

TEST_CASE("a call is checked against the introspection and answers its values",
          "[platform][dbus]") {
    Proxied p;
    if (!p.w.bus) {
        SKIP("no dbus-daemon");
    }
    auto& w = p.w;
    const auto sum = w.wait(p.opened.proxy->call(w.scheduler, "Add", {2, 3}, w.scope.stop_token()));
    REQUIRE(sum.value);
    CHECK(*sum.value == std::vector<Json>{5});
    const auto pair =
        w.wait(p.opened.proxy->call(w.scheduler, "Pair", {"abc"}, w.scope.stop_token()));
    REQUIRE(pair.value);
    CHECK(*pair.value == std::vector<Json>{"abc", 3});
    const auto unknown =
        w.wait(p.opened.proxy->call(w.scheduler, "Nope", {}, w.scope.stop_token()));
    REQUIRE(unknown.error);
    CHECK(std::string(unknown.error->what()) == "org.lunebar.Test has no method Nope");
    const auto few = w.wait(p.opened.proxy->call(w.scheduler, "Add", {1}, w.scope.stop_token()));
    REQUIRE(few.error);
    CHECK(std::string(few.error->what()) == "Add: takes 2 arguments, not 1");
    const auto failed = w.wait(p.opened.proxy->call(w.scheduler, "Fail", {}, w.scope.stop_token()));
    REQUIRE(failed.error);
    CHECK(std::string(failed.error->what()) == "it failed");
}

TEST_CASE("a signal comes with its name and arguments", "[platform][dbus]") {
    Proxied p;
    if (!p.w.bus) {
        SKIP("no dbus-daemon");
    }
    auto& w = p.w;
    (void)w.wait(p.opened.proxy->call(w.scheduler, "Emit", {"hi"}, w.scope.stop_token()));
    REQUIRE(w.loop.pump([&] { return !p.opened.signals.empty(); }));
    CHECK(p.opened.signals.front().first == "Ping");
    CHECK(p.opened.signals.front().second == Json::parse(R"(["hi"])"));
}

TEST_CASE("only a writable property is set, from the type it declares", "[platform][dbus]") {
    Proxied p;
    if (!p.w.bus) {
        SKIP("no dbus-daemon");
    }
    auto& w = p.w;
    const auto set =
        w.wait(finished(p.opened.proxy->set(w.scheduler, "Count", 9, w.scope.stop_token())));
    CHECK(set.value);
    REQUIRE(w.loop.pump([&] { return !p.opened.properties.empty(); }));
    CHECK(p.opened.properties.back()["Count"] == 9);
    const auto readonly =
        w.wait(finished(p.opened.proxy->set(w.scheduler, "Name", "x", w.scope.stop_token())));
    REQUIRE(readonly.error);
    CHECK(std::string(readonly.error->what()) == "Name isn't a writable property");
    const auto wrong =
        w.wait(finished(p.opened.proxy->set(w.scheduler, "Count", "x", w.scope.stop_token())));
    REQUIRE(wrong.error);
    CHECK_THAT(std::string(wrong.error->what()), Catch::Matchers::StartsWith("Count: "));
}

TEST_CASE("a call keeps what it needs when its proxy is gone", "[platform][dbus]") {
    Proxied p;
    if (!p.w.bus) {
        SKIP("no dbus-daemon");
    }
    auto& w = p.w;
    auto calling = p.opened.proxy->call(w.scheduler, "Add", {1, 2}, w.scope.stop_token());
    p.opened.proxy.reset();
    const auto sum = w.wait(std::move(calling));
    REQUIRE(sum.value);
    CHECK(*sum.value == std::vector<Json>{3});
}

TEST_CASE("an object manager is a tree, told again as it changes", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    testing::FakeService service(w.bus->connect());
    service.own_name(true);
    std::vector<Json> trees;
    auto opened = w.wait(Objects::open(
        w.scheduler, w.bus->connect(), testing::kName, testing::kManagerPath,
        [&trees](const Json& tree) { trees.push_back(tree); }, w.scope.stop_token()));
    REQUIRE(opened.value);
    const auto& objects = **opened.value;
    CHECK(objects.tree() ==
          Json::parse(R"({"/org/lunebar/Test":{"org.lunebar.Test":{"Count":0,"Name":"test"}}})"));
    service.set_count(1);
    service.set_count(2);
    service.set_count(3);
    // How the three signals split into dispatches depends on timing, so a burst may be told as
    // more than one tree; it ends on the last value and then says nothing more.
    const auto counted = [&] {
        return !trees.empty() &&
               trees.back()["/org/lunebar/Test"]["org.lunebar.Test"]["Count"] == 3;
    };
    REQUIRE(w.loop.pump(counted));
    const auto told = trees.size();
    CHECK(told <= 3);
    w.loop.pump_for(50ms);
    CHECK(trees.size() == told);
}

TEST_CASE("an object manager tells nothing once dropped", "[platform][dbus]") {
    World w;
    if (!w.bus) {
        SKIP("no dbus-daemon");
    }
    testing::FakeService service(w.bus->connect());
    service.own_name(true);
    int told = 0;
    auto opened = w.wait(Objects::open(
        w.scheduler, w.bus->connect(), testing::kName, testing::kManagerPath,
        [&told](const Json&) { ++told; }, w.scope.stop_token()));
    REQUIRE(opened.value);
    service.set_count(1); // a report is queued...
    opened.value.reset(); // ...and the manager goes first
    w.loop.pump_for(50ms);
    CHECK(told == 0);
}
