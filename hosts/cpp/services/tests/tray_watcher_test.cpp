#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/services/tray/watcher.hpp"

#include "../../platform/tests/dbus_world.hpp"

#include <giomm/dbusconnection.h>

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::tray;
using lunebar::platform::dbus::CallMode;
using lunebar::platform::dbus::Connection;
using lunebar::platform::dbus::NameOwner;
using lunebar::platform::dbus::Object;
using lunebar::testing::World;

namespace {

constexpr auto kApp = "org.test.App";
constexpr auto kItem = "org.test.App/StatusNotifierItem";

Glib::VariantContainerBase text(const char* value) {
    return Glib::VariantContainerBase::create_tuple(Glib::Variant<Glib::ustring>::create(value));
}

// A watcher on one connection of a private bus, and apps on others.
struct Rig {
    World world;
    Connection watcher_connection;
    Connection app;

    Rig() {
        if (world.bus) {
            watcher_connection = world.bus->connect();
            app = world.bus->connect();
        }
    }

    Object watcher_at() const {
        return {.name = std::string(kWatcherName),
                .path = std::string(kWatcherPath),
                .iface = std::string(kWatcherName)};
    }

    void call(const std::string& method, const Glib::VariantContainerBase& parameters) {
        const auto reply =
            world.wait(platform::dbus::call(world.scheduler, app, watcher_at(), method, parameters,
                                            CallMode::NoAutoStart, world.scope.stop_token()));
        REQUIRE(reply.value);
    }

    std::vector<std::string> registered() {
        const auto reply = world.wait(platform::dbus::call(
            world.scheduler, app,
            {.name = std::string(kWatcherName),
             .path = std::string(kWatcherPath),
             .iface = "org.freedesktop.DBus.Properties"},
            "Get",
            Glib::VariantContainerBase::create_tuple(
                {Glib::Variant<Glib::ustring>::create(std::string(kWatcherName)),
                 Glib::Variant<Glib::ustring>::create("RegisteredStatusNotifierItems")}),
            CallMode::NoAutoStart, world.scope.stop_token()));
        REQUIRE(reply.value);
        const auto boxed = Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::VariantBase>>(
            reply.value->get_child(0));
        const auto names =
            Glib::VariantBase::cast_dynamic<Glib::Variant<std::vector<Glib::ustring>>>(boxed.get())
                .get();
        return {names.begin(), names.end()};
    }

    bool host_registered() {
        const auto reply = world.wait(platform::dbus::call(
            world.scheduler, app,
            {.name = std::string(kWatcherName),
             .path = std::string(kWatcherPath),
             .iface = "org.freedesktop.DBus.Properties"},
            "Get",
            Glib::VariantContainerBase::create_tuple(
                {Glib::Variant<Glib::ustring>::create(std::string(kWatcherName)),
                 Glib::Variant<Glib::ustring>::create("IsStatusNotifierHostRegistered")}),
            CallMode::NoAutoStart, world.scope.stop_token()));
        REQUIRE(reply.value);
        const auto boxed = Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::VariantBase>>(
            reply.value->get_child(0));
        return Glib::VariantBase::cast_dynamic<Glib::Variant<bool>>(boxed.get()).get();
    }
};

} // namespace

TEST_CASE("an app registers an item, which goes with its bus name", "[tray][watcher]") {
    Rig rig;
    if (!rig.world.bus) {
        SKIP("no dbus-daemon");
    }
    Watcher watcher(rig.world.scheduler, rig.watcher_connection);
    REQUIRE(rig.world.loop.pump([&] { return watcher.owns_name(); }));

    std::vector<std::string> heard;
    const auto subscription = rig.app->signal_subscribe(
        [&](const Connection&, const Glib::ustring&, const Glib::ustring&, const Glib::ustring&,
            const Glib::ustring& signal, const Glib::VariantContainerBase& parameters) {
            heard.push_back(signal.raw() + " " + parameters.print());
        },
        std::string(kWatcherName), std::string(kWatcherName));

    std::optional<NameOwner> owner;
    owner.emplace(rig.app, kApp, [](bool) {});
    rig.call("RegisterStatusNotifierItem", text(kItem));
    CHECK(rig.registered() == std::vector<std::string>{kItem});
    CHECK(watcher.items() == std::vector<std::string>{kItem});

    owner.reset();
    REQUIRE(rig.world.loop.pump([&] { return watcher.items().empty(); }));
    CHECK(rig.registered().empty());
    REQUIRE(rig.world.loop.pump([&] { return heard.size() >= 2; }));
    CHECK(heard[0] == std::string("StatusNotifierItemRegistered ('") + kItem + "',)");
    CHECK(heard[1] == std::string("StatusNotifierItemUnregistered ('") + kItem + "',)");
    rig.app->signal_unsubscribe(subscription);
}

TEST_CASE("an item registered again is listed once and announced again", "[tray][watcher]") {
    Rig rig;
    if (!rig.world.bus) {
        SKIP("no dbus-daemon");
    }
    Watcher watcher(rig.world.scheduler, rig.watcher_connection);
    REQUIRE(rig.world.loop.pump([&] { return watcher.owns_name(); }));
    std::size_t announced = 0;
    const auto subscription = rig.app->signal_subscribe(
        [&](const Connection&, const Glib::ustring&, const Glib::ustring&, const Glib::ustring&,
            const Glib::ustring&, const Glib::VariantContainerBase&) { ++announced; },
        std::string(kWatcherName), std::string(kWatcherName), "StatusNotifierItemRegistered");
    const NameOwner owner(rig.app, kApp, [](bool) {});
    rig.call("RegisterStatusNotifierItem", text(kItem));
    rig.call("RegisterStatusNotifierItem", text(kItem));
    CHECK(rig.world.loop.pump([&] { return announced == 2; }));
    CHECK(rig.registered().size() == 1);
    rig.app->signal_unsubscribe(subscription);
}

TEST_CASE("a registration that means nothing is ignored", "[tray][watcher]") {
    Rig rig;
    if (!rig.world.bus) {
        SKIP("no dbus-daemon");
    }
    Watcher watcher(rig.world.scheduler, rig.watcher_connection);
    REQUIRE(rig.world.loop.pump([&] { return watcher.owns_name(); }));
    rig.call("RegisterStatusNotifierItem", text("not a name"));
    rig.call("RegisterStatusNotifierItem", text(""));
    CHECK(rig.registered().empty());
}

TEST_CASE("a host is registered while its bus name lives", "[tray][watcher]") {
    Rig rig;
    if (!rig.world.bus) {
        SKIP("no dbus-daemon");
    }
    Watcher watcher(rig.world.scheduler, rig.watcher_connection);
    REQUIRE(rig.world.loop.pump([&] { return watcher.owns_name(); }));
    CHECK_FALSE(rig.host_registered());
    // The host is the sender, whatever the argument names.
    rig.call("RegisterStatusNotifierHost", text(kApp));
    CHECK(rig.host_registered());
}

TEST_CASE("a second watcher waits in line and takes over", "[tray][watcher]") {
    Rig rig;
    if (!rig.world.bus) {
        SKIP("no dbus-daemon");
    }
    const auto second_connection = rig.world.bus->connect();
    auto first = std::make_unique<Watcher>(rig.world.scheduler, rig.watcher_connection);
    REQUIRE(rig.world.loop.pump([&] { return first->owns_name(); }));
    Watcher second(rig.world.scheduler, second_connection);
    rig.world.loop.pump_for(std::chrono::milliseconds(100));
    CHECK_FALSE(second.owns_name());
    first.reset();
    CHECK(rig.world.loop.pump([&] { return second.owns_name(); }));
}
