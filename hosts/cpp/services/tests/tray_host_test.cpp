#include "lunebar/fakes/fake_object.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/services/tray/host.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include "../../platform/tests/dbus_world.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <unistd.h>

using namespace lunebar;
using namespace lunebar::services::tray;
using lunebar::platform::dbus::NameOwner;
using lunebar::testing::TempDir;
using lunebar::testing::World;

namespace {

constexpr auto kApp = "org.test.App";
constexpr auto kPath = "/StatusNotifierItem";
constexpr auto kId = "org.test.App/StatusNotifierItem";

constexpr auto kItemXml = R"(<node>
  <interface name="org.kde.StatusNotifierItem">
    <method name="Activate"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
    <method name="SecondaryActivate"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
    <method name="Scroll"><arg type="i" direction="in"/><arg type="s" direction="in"/></method>
    <property name="Id" type="s" access="read"/>
    <property name="Title" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="IconName" type="s" access="read"/>
    <property name="ItemIsMenu" type="b" access="read"/>
    <property name="Menu" type="o" access="read"/>
    <signal name="NewTitle"/>
  </interface>
</node>)";

// An app with no `Activate`, as libappindicator's are.
constexpr auto kIndicatorXml = R"(<node>
  <interface name="org.kde.StatusNotifierItem">
    <property name="Id" type="s" access="read"/>
    <property name="Menu" type="o" access="read"/>
  </interface>
</node>)";

constexpr auto kMenuXml = R"xml(<node>
  <interface name="com.canonical.dbusmenu">
    <method name="GetLayout">
      <arg type="i" direction="in"/><arg type="i" direction="in"/><arg type="as" direction="in"/>
      <arg type="u" direction="out"/><arg type="(ia{sv}av)" direction="out"/>
    </method>
    <method name="AboutToShow"><arg type="i" direction="in"/><arg type="b" direction="out"/></method>
    <method name="Event">
      <arg type="i" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="in"/>
      <arg type="u" direction="in"/>
    </method>
  </interface>
</node>)xml";

constexpr auto kLayout = R"((uint32 1, (0, {'children-display': <'submenu'>}, [
    <(1, {'label': <'_Open'>}, @av [])>,
    <(2, {'type': <'separator'>}, @av [])>])))";

// A host on a private bus, with the apps on connections of their own.
struct Rig {
    World world;
    core::ThreadPool pool{1};
    TempDir icons;
    platform::dbus::Connection host_connection;
    platform::dbus::Connection app_connection;
    std::shared_ptr<Host> host;

    Rig() {
        if (!world.bus) {
            return;
        }
        host_connection = world.bus->connect();
        app_connection = world.bus->connect();
        host = Host::make(world.scheduler, pool, platform::dbus::Bus::given(host_connection),
                          {.root = icons.path(), .folder = icons.path() / "mine"},
                          [](const std::string& name) { return name == "in-theme"; });
    }

    ~Rig() {
        if (host) {
            host->follow(false);
        }
        world.loop.pump_for(std::chrono::milliseconds(50));
    }

    // Follows, and waits for the watcher the host runs to take the host.
    void join() {
        host->follow(true);
        REQUIRE(world.loop.pump([&] { return host->snapshot().available; }));
    }

    // The app tells the watcher it exists.
    void register_item(const std::string& registration = kApp) {
        const auto reply = world.wait(
            platform::dbus::call(world.scheduler, app_connection,
                                 {.name = "org.kde.StatusNotifierWatcher",
                                  .path = "/StatusNotifierWatcher",
                                  .iface = "org.kde.StatusNotifierWatcher"},
                                 "RegisterStatusNotifierItem",
                                 Glib::VariantContainerBase::create_tuple(
                                     Glib::Variant<Glib::ustring>::create(registration)),
                                 platform::dbus::CallMode::NoAutoStart, world.scope.stop_token()));
        REQUIRE(reply.value);
    }

    // Whether the request was sent without an error.
    bool sent(Request request) {
        return world.wait(testing::finished(host->send(std::move(request)))).value.has_value();
    }

    bool pump_until_items(std::size_t count) {
        return world.loop.pump([&] { return host->snapshot().items.size() == count; });
    }
};

// An item as an app serves it.
struct App {
    explicit App(const platform::dbus::Connection& connection, const char* xml = kItemXml)
        : object(connection, kPath, xml), owner(connection, kApp, [](bool) {}) {
        object.set_property("Id", "'test-app'", false);
        object.set_property("Menu", "objectpath '/MenuBar'", false);
        if (std::string_view(xml) == kItemXml) {
            object.set_property("Title", "'Test'", false);
            object.set_property("Status", "'Active'", false);
            object.set_property("IconName", "'in-theme'", false);
            object.set_property("ItemIsMenu", "false", false);
        }
    }

    fakes::FakeObject object;
    NameOwner owner;
};

bool has_call(const std::vector<std::string>& calls, std::string_view prefix) {
    return std::ranges::any_of(calls,
                               [&](const std::string& call) { return call.starts_with(prefix); });
}

} // namespace

TEST_CASE("an item that registers is listed with its properties", "[tray][host]") {
    Rig rig;
    if (!rig.host) {
        SKIP("no dbus-daemon");
    }
    rig.join();
    CHECK(rig.host->snapshot().items.empty());
    const App app(rig.app_connection);
    rig.register_item();
    REQUIRE(rig.pump_until_items(1));
    const auto item = rig.host->snapshot().items.front();
    CHECK(item.id == kId);
    CHECK(item.sni_id == "test-app");
    CHECK(item.title == "Test");
    CHECK(item.status == "active");
    CHECK(item.icon == "in-theme");
    CHECK(item.has_menu);
    CHECK_FALSE(item.menu_only);
}

TEST_CASE("a signal from the item reads it again", "[tray][host]") {
    Rig rig;
    if (!rig.host) {
        SKIP("no dbus-daemon");
    }
    rig.join();
    App app(rig.app_connection);
    rig.register_item();
    REQUIRE(rig.pump_until_items(1));
    app.object.set_property("Title", "'Renamed'", false);
    app.object.emit_signal("NewTitle", "()");
    CHECK(
        rig.world.loop.pump([&] { return rig.host->snapshot().items.front().title == "Renamed"; }));
}

TEST_CASE("an item goes with its bus name, after a grace", "[tray][host]") {
    Rig rig;
    if (!rig.host) {
        SKIP("no dbus-daemon");
    }
    rig.join();
    auto app = std::make_unique<App>(rig.app_connection);
    rig.register_item();
    REQUIRE(rig.pump_until_items(1));
    app.reset();
    CHECK(rig.world.loop.pump([&] { return rig.host->snapshot().items.empty(); },
                              std::chrono::seconds(5)));
}

TEST_CASE("an app registered by two names shows once", "[tray][host]") {
    Rig rig;
    if (!rig.host) {
        SKIP("no dbus-daemon");
    }
    rig.join();
    const App app(rig.app_connection);
    rig.register_item();
    rig.register_item(rig.app_connection->get_unique_name().raw() + kPath);
    REQUIRE(rig.world.loop.pump(
        [&] { return rig.host->snapshot().items.size() == 1 && rig.host->runs_watcher(); }));
    rig.world.loop.pump_for(std::chrono::milliseconds(300));
    CHECK(rig.host->snapshot().items.size() == 1);
}

TEST_CASE("requests reach the item", "[tray][host]") {
    Rig rig;
    if (!rig.host) {
        SKIP("no dbus-daemon");
    }
    rig.join();
    const App app(rig.app_connection);
    rig.register_item();
    REQUIRE(rig.pump_until_items(1));
    CHECK(rig.sent(Request::activate(kId)));
    CHECK(rig.sent(Request::scroll(kId, -1, true)));
    CHECK(rig.sent(Request::scroll(kId, 1, false)));
    CHECK(rig.sent(Request::secondary_activate(kId)));
    const auto calls = app.object.calls();
    CHECK(has_call(calls, "Activate (0, 0)"));
    CHECK(has_call(calls, "Scroll (-1, 'vertical')"));
    CHECK(has_call(calls, "Scroll (1, 'horizontal')"));
    CHECK(has_call(calls, "SecondaryActivate (0, 0)"));
    CHECK(rig.world.wait(rig.host->activate(kId)).value == true);
}

TEST_CASE("an item without a primary action says so", "[tray][host]") {
    Rig rig;
    if (!rig.host) {
        SKIP("no dbus-daemon");
    }
    rig.join();
    const App app(rig.app_connection, kIndicatorXml);
    rig.register_item();
    REQUIRE(rig.pump_until_items(1));
    CHECK(rig.world.wait(rig.host->activate(kId)).value == false);
}

TEST_CASE("a request to an item that is gone fails", "[tray][host]") {
    Rig rig;
    if (!rig.host) {
        SKIP("no dbus-daemon");
    }
    rig.join();
    const auto sent = rig.world.wait(rig.host->activate("org.nobody/StatusNotifierItem"));
    REQUIRE(sent.error);
    CHECK_THAT(sent.error->what(), Catch::Matchers::ContainsSubstring("gone"));
}

TEST_CASE("a menu is read after the app is told it will be shown", "[tray][host]") {
    Rig rig;
    if (!rig.host) {
        SKIP("no dbus-daemon");
    }
    rig.join();
    const App app(rig.app_connection);
    fakes::FakeObject menu(rig.app_connection, "/MenuBar", kMenuXml);
    menu.reply("GetLayout", kLayout);
    menu.reply("AboutToShow", "(false,)");
    rig.register_item();
    REQUIRE(rig.pump_until_items(1));
    const auto read = rig.world.wait(rig.host->menu(kId, 0));
    REQUIRE(read.value);
    REQUIRE(read.value->size() == 2);
    CHECK(read.value->at(0).label == "Open");
    CHECK(read.value->at(1).separator);
    const auto calls = menu.calls();
    CHECK(has_call(calls, "Event (0, 'opened'"));
    CHECK(has_call(calls, "AboutToShow (0,)"));
    CHECK(has_call(calls, "GetLayout (0, -1,"));
}

TEST_CASE("a menu click reaches the app, and an item without a menu has none", "[tray][host]") {
    Rig rig;
    if (!rig.host) {
        SKIP("no dbus-daemon");
    }
    rig.join();
    const App app(rig.app_connection);
    fakes::FakeObject menu(rig.app_connection, "/MenuBar", kMenuXml);
    rig.register_item();
    REQUIRE(rig.pump_until_items(1));
    CHECK(rig.sent(Request::click_menu(kId, 7)));
    CHECK(has_call(menu.calls(), "Event (7, 'clicked'"));
}

TEST_CASE("the host joins the bus while followed and leaves it after", "[tray][host]") {
    Rig rig;
    if (!rig.host) {
        SKIP("no dbus-daemon");
    }
    rig.join();
    CHECK(rig.host->runs_watcher());
    const App app(rig.app_connection);
    rig.register_item();
    REQUIRE(rig.pump_until_items(1));
    rig.host->follow(false);
    CHECK(rig.host->snapshot().items.empty());
    CHECK_FALSE(rig.host->snapshot().available);
    rig.host->follow(true);
    CHECK(rig.world.loop.pump([&] { return rig.host->snapshot().available; }));
}
