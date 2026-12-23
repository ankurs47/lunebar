#include "lunebar/services/network/model.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::services::network;

namespace {

using Path = Glib::DBusObjectPathString;
using Record = std::map<Glib::ustring, Glib::VariantBase>;

template <typename T> Glib::VariantBase of(const T& value) {
    return Glib::Variant<T>::create(value);
}

Glib::VariantBase text(const char* value) {
    return of(Glib::ustring(value));
}

Glib::VariantBase path(const char* value) {
    return of(Path(value));
}

Glib::VariantBase paths(std::initializer_list<const char*> list) {
    std::vector<Path> found;
    for (const auto* each : list) {
        found.emplace_back(each);
    }
    return of(found);
}

Glib::VariantBase name(const std::string& ssid) {
    return of(std::vector<unsigned char>(ssid.begin(), ssid.end()));
}

Properties access_point(const std::string& ssid, std::uint8_t strength, std::uint32_t mhz,
                        std::uint32_t rsn) {
    return {{"Ssid", name(ssid)},
            {"Strength", of(strength)},
            {"Frequency", of(mhz)},
            {"Flags", of(std::uint32_t{1})},
            {"WpaFlags", of(std::uint32_t{0})},
            {"RsnFlags", of(rsn)}};
}

Properties device(std::uint32_t kind, const char* interface, const char* mac) {
    return {{"DeviceType", of(kind)}, {"Interface", text(interface)}, {"HwAddress", text(mac)}};
}

Properties connection(const char* id, const char* type, const char* uuid,
                      std::initializer_list<const char*> devices, const char* ip4,
                      const char* point) {
    return {{"Id", text(id)},         {"Type", text(type)},
            {"Uuid", text(uuid)},     {"Devices", paths(devices)},
            {"Ip4Config", path(ip4)}, {"SpecificObject", path(point)}};
}

Settings saved(const char* uuid, const char* name, const char* kind,
               std::optional<std::string> ssid) {
    return {.uuid = uuid, .name = name, .kind = kind, .ssid = std::move(ssid)};
}

// A machine on Wi-Fi with a VPN up, an unplugged Ethernet port, loopback, three access points
// (two of one SSID, one hidden) and saved profiles.
Model model() {
    Model found;
    found.available = true;
    found.root = {{"State", of(std::uint32_t{70})},
                  {"Connectivity", of(std::uint32_t{4})},
                  {"PrimaryConnection", path("/AC/wifi")},
                  {"ActiveConnections", paths({"/AC/lo", "/AC/vpn", "/AC/wifi"})},
                  {"Devices", paths({"/D/wlan", "/D/eth", "/D/lo"})},
                  {"WirelessEnabled", of(true)}};
    found.devices["/D/wlan"] = device(2, "wlp5s0", "AA:BB");
    found.devices["/D/eth"] = device(1, "enp6s0", "CC:DD");
    found.devices["/D/lo"] = device(32, "lo", "");
    found.wireless["/D/wlan"] = {{"AccessPoints", paths({"/AP/1", "/AP/2", "/AP/3", "/AP/hidden"})},
                                 {"ActiveAccessPoint", path("/AP/2")}};
    found.active["/AC/lo"] = connection("lo", "loopback", "u-lo", {"/D/lo"}, "/", "/");
    found.active["/AC/vpn"] = connection("Work", "vpn", "u-vpn", {}, "/", "/");
    // Roamed: the connection still names the access point it started on.
    found.active["/AC/wifi"] =
        connection("Home", "802-11-wireless", "u-home", {"/D/wlan"}, "/IP/1", "/AP/1");
    const Record address{{"address", text("192.168.1.20")}, {"prefix", of(std::uint32_t{24})}};
    const Record nameserver{{"address", text("1.1.1.1")}};
    found.ip4["/IP/1"] = {{"AddressData", of(std::vector<Record>{address})},
                          {"Gateway", text("192.168.1.1")},
                          {"NameserverData", of(std::vector<Record>{nameserver})}};
    found.access_points["/AP/1"] = access_point("Home", 40, 2437, 0x100);
    found.access_points["/AP/2"] = access_point("Home", 70, 5180, 0x100);
    found.access_points["/AP/3"] = access_point("Cafe", 90, 2412, 0);
    found.access_points["/AP/hidden"] = access_point(std::string(2, '\0'), 99, 2412, 0x100);
    found.profiles["/S/1"] = saved("u-home", "Home", "802-11-wireless", "Home");
    found.profiles["/S/2"] = saved("u-vpn", "Work", "vpn", std::nullopt);
    found.profiles["/S/3"] = saved("u-lo", "lo", "loopback", std::nullopt);
    return found;
}

} // namespace

TEST_CASE("the state and the links, primary first, loopback left out", "[services][network]") {
    const auto snapshot = snapshot_of(model());
    CHECK(snapshot.state == "connected");
    CHECK(snapshot.connectivity == "full");
    CHECK(snapshot.has_wifi);
    CHECK(snapshot.wifi_enabled);
    CHECK(snapshot.primary == "/AC/wifi");
    REQUIRE(snapshot.links.size() == 2);
    CHECK(snapshot.links[0].id == "/AC/wifi");
    CHECK(snapshot.links[1].id == "/AC/vpn");
    const auto& wifi = snapshot.links[0];
    CHECK(wifi.kind == "wifi");
    CHECK(wifi.name == "Home");
    CHECK(wifi.device == "wlp5s0");
    CHECK(wifi.strength == 70.0); // the device's active access point's
    CHECK(wifi.addresses == std::vector<std::string>{"192.168.1.20/24"});
    CHECK(wifi.gateway == "192.168.1.1");
    CHECK(wifi.dns == std::vector<std::string>{"1.1.1.1"});
    CHECK(wifi.hw_address == "AA:BB");
    const auto& vpn = snapshot.links[1];
    CHECK(vpn.kind == "vpn");
    CHECK_FALSE(vpn.device);
    CHECK_FALSE(vpn.strength);
    CHECK(vpn.addresses.empty());
}

TEST_CASE("networks are one per ssid, active first, hidden left out", "[services][network]") {
    const auto snapshot = snapshot_of(model());
    REQUIRE(snapshot.networks.size() == 2);
    const auto& home = snapshot.networks[0];
    CHECK(home.ssid == "Home");
    CHECK(home.strength == 70.0);
    CHECK(home.security == "wpa2");
    CHECK(home.band == "5");
    CHECK(home.active);
    CHECK(home.known);
    const auto& cafe = snapshot.networks[1];
    CHECK(cafe.ssid == "Cafe");
    CHECK(cafe.strength == 90.0);
    CHECK(cafe.security == "wep");
    CHECK(cafe.band == "2.4");
    CHECK_FALSE(cafe.active);
    CHECK_FALSE(cafe.known);
}

TEST_CASE("profiles are by name with their activity", "[services][network]") {
    const auto snapshot = snapshot_of(model());
    REQUIRE(snapshot.connections.size() == 2);
    CHECK(snapshot.connections[0] ==
          Profile{.id = "u-home", .name = "Home", .kind = "wifi", .active = true});
    CHECK(snapshot.connections[1] ==
          Profile{.id = "u-vpn", .name = "Work", .kind = "vpn", .active = true});
}

TEST_CASE("wanted follows what the model names", "[services][network]") {
    const auto found = model();
    const auto all = wanted(found, true);
    CHECK(all.wireless == std::set<std::string>{"/D/wlan"});
    CHECK(all.ip4 == std::set<std::string>{"/IP/1"});
    CHECK(all.devices.size() == 3);
    CHECK(all.active.size() == 3);
    CHECK(all.access_points.size() == 4);
    CHECK(wanted(found, false).access_points == std::set<std::string>{"/AP/2"}); // the active only
}

TEST_CASE("security comes from the flags", "[services][network]") {
    CHECK(security_of(0, 0, 0) == "open");
    CHECK(security_of(1, 0, 0) == "wep");
    CHECK(security_of(1, 0, 0x100) == "wpa2");
    CHECK(security_of(1, 0, 0x400) == "wpa3");
    CHECK(security_of(1, 0, 0x500) == "wpa3"); // WPA2/WPA3 transition
    CHECK(security_of(1, 0x200, 0) == "enterprise");
    CHECK(security_of(0, 0, 0x800) == "open"); // Enhanced Open
}

TEST_CASE("without NetworkManager everything is neutral", "[services][network]") {
    auto quiet = model(); // a root gone quiet still has its profiles and devices cached
    quiet.available = false;
    const auto snapshot = snapshot_of(quiet);
    CHECK(snapshot == Snapshot{});
    CHECK(snapshot.state == "disconnected");
    CHECK(snapshot.connectivity == "unknown");
}

TEST_CASE("a profile's settings are read from its reply", "[services][network]") {
    AllSettings all;
    all["connection"] = {
        {"id", text("Home")}, {"uuid", text("u-1")}, {"type", text("802-11-wireless")}};
    all["802-11-wireless"] = {{"ssid", name("Home")}};
    const auto settings = settings_of(all);
    REQUIRE(settings);
    CHECK(settings->uuid == "u-1");
    CHECK(settings->name == "Home");
    CHECK(settings->ssid == "Home");
    CHECK_FALSE(settings_of({}));
}

TEST_CASE("a new Wi-Fi profile takes a password where it needs one", "[services][network]") {
    const auto open = new_wifi("Cafe", "open", std::nullopt);
    REQUIRE(open);
    CHECK_FALSE(open->contains("802-11-wireless-security"));
    CHECK(new_wifi("Home", "wpa2", std::nullopt).error() == "needs a password");
    CHECK(new_wifi("Home", "wpa2", "").error() == "needs a password");
    const auto secured = new_wifi("Home", "wpa3", "hunter22");
    REQUIRE(secured);
    const auto& security = secured->at("802-11-wireless-security");
    CHECK(Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(security.at("key-mgmt"))
              .get() == "sae");
    CHECK(new_wifi("Corp", "enterprise", "x").error() == "needs the connection editor");
}

TEST_CASE("a hidden network has no name", "[services][network]") {
    const std::vector<unsigned char> zeros(3, 0);
    CHECK_FALSE(ssid_of(zeros));
    CHECK_FALSE(ssid_of({}));
    const std::vector<unsigned char> home{'H', 'i'};
    CHECK(ssid_of(home) == "Hi");
}
