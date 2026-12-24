#include "lunebar/services/bluetooth/convert.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::services::bluetooth;
using lunebar::platform::dbus::Json;

namespace {

constexpr auto kHci0 = "/org/bluez/hci0";

Json adapter(bool powered) {
    return {{std::string(kAdapterInterface), {{"Powered", powered}, {"Discovering", false}}}};
}

Json device(const std::string& adapter_path, const std::string& address, const Json& extra) {
    Json properties = {{"Address", address}, {"Adapter", adapter_path}};
    properties.update(extra);
    return {{std::string(kDeviceInterface), properties}};
}

} // namespace

TEST_CASE("no adapter is unavailable", "[services][bluetooth]") {
    CHECK(snapshot_of(Json::object(), {}) == Snapshot{});
    CHECK_FALSE(adapter_path(Json::object()));
}

TEST_CASE("the first adapter is used with its own devices", "[services][bluetooth]") {
    const Json named = {{"Name", "Pods"}, {"Alias", "Pods"}};
    Json tree = Json::object();
    tree["/org/bluez/hci1"] = adapter(false);
    tree[kHci0] = adapter(true);
    tree["/org/bluez/hci1/dev_1"] = device("/org/bluez/hci1", "00:00:00:00:00:01", named);
    tree["/org/bluez/hci0/dev_2"] = device(kHci0, "00:00:00:00:00:02", named);
    const auto found = snapshot_of(tree, {});
    CHECK(found.available);
    CHECK(found.powered);
    REQUIRE(found.devices.size() == 1);
    CHECK(found.devices[0].id == "00:00:00:00:00:02");
    CHECK(device_path(tree, "00:00:00:00:00:02") == "/org/bluez/hci0/dev_2");
    CHECK_FALSE(device_path(tree, "00:00:00:00:00:01"));
}

TEST_CASE("unnamed scan results are left out and the rest ordered", "[services][bluetooth]") {
    const auto named = [](const std::string& alias) {
        return Json{{"Alias", alias}, {"Name", alias}};
    };
    Json mouse = device(kHci0, "00:00:00:00:00:03", {{"Alias", "mouse"}, {"Paired", true}});
    mouse["org.bluez.Battery1"] = {{"Percentage", 40}};
    Json tree = Json::object();
    tree[kHci0] = adapter(true);
    tree["/org/bluez/hci0/a"] =
        device(kHci0, "00:00:00:00:00:01", {{"Alias", "00-00-00-00-00-01"}});
    tree["/org/bluez/hci0/b"] = device(kHci0, "00:00:00:00:00:06", {{"Alias", ""}, {"Name", ""}});
    tree["/org/bluez/hci0/c"] = device(kHci0, "00:00:00:00:00:02", named("Zed"));
    tree["/org/bluez/hci0/d"] = device(kHci0, "00:00:00:00:00:04", named("Apple"));
    tree["/org/bluez/hci0/e"] = mouse;
    tree["/org/bluez/hci0/f"] = device(kHci0, "00:00:00:00:00:05",
                                       {{"Alias", "Pods"}, {"Connected", true}, {"Paired", true}});
    const auto found = snapshot_of(tree, {"00:00:00:00:00:05"});
    std::vector<std::string> names;
    names.reserve(found.devices.size());
    for (const auto& each : found.devices) {
        names.push_back(each.name);
    }
    CHECK(names == std::vector<std::string>{"Pods", "mouse", "Apple", "Zed"});
    CHECK(found.devices[0].busy);
    CHECK_FALSE(found.devices[1].busy);
    CHECK(found.devices[1].battery == 40.0);
}
