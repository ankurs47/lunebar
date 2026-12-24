#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/network/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::services::network;
using namespace std::chrono_literals;
using contract::HostError;
using contract::Value;

namespace {

Network network(std::string ssid, std::string_view security, bool known, bool active) {
    Network found;
    found.ssid = std::move(ssid);
    found.strength = 60.0;
    found.security = security;
    found.band = "5";
    found.active = active;
    found.known = known;
    return found;
}

Snapshot snapshot() {
    Link home;
    home.id = "/AC/1";
    home.kind = "wifi";
    home.name = "Home";
    home.device = "wlan0";
    home.strength = 60.0;
    Snapshot result;
    result.available = true;
    result.state = "connected";
    result.primary = "/AC/1";
    result.links = {home};
    result.has_wifi = true;
    result.wifi_enabled = true;
    result.networks = {network("Home", "wpa2", true, true), network("Cafe", "wpa2", false, false)};
    return result;
}

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>();
    std::shared_ptr<NetworkService> service = NetworkService::make(scheduler, fake);

    Faked() {
        service->feeds()->set_linger(0ms);
        fake->set(snapshot());
    }

    // How an async method ended: its error text, or empty.
    std::string settle(std::string method, contract::ValueArray args) {
        core::TaskScope scope;
        auto outcome = std::make_shared<std::string>("pending");
        scope.spawn(
            [](std::shared_ptr<NetworkService> each, std::string name, contract::ValueArray given,
               std::shared_ptr<std::string> out) -> core::Task<void> {
                try {
                    (void)co_await each->call_async(std::move(name), std::move(given), {});
                    *out = "";
                } catch (const HostError& error) {
                    *out = error.what();
                }
            },
            service, std::move(method), std::move(args), outcome);
        scheduler.run_until_idle();
        scheduler.advance(std::chrono::milliseconds::zero());
        scheduler.run_until_idle();
        return *outcome;
    }
};

Value joined_with(std::string_view password) {
    return Value::object({{"password", Value(std::string(password))}});
}

} // namespace

TEST_CASE("the backend follows each feed", "[services][network]") {
    Faked f;
    CHECK(f.fake->following() == Follow{});
    {
        const auto state = f.service->feeds()->acquire("state");
        const auto rates = f.service->feeds()->acquire("rates");
        CHECK(f.fake->following() == Follow{.state = true, .networks = false, .rates = true});
    }
    f.scheduler.run_until_idle();
    CHECK(f.fake->following() == Follow{});
}

TEST_CASE("the primary link and networks are published by id", "[services][network]") {
    const Faked f;
    const auto values = f.service->published()->values();
    CHECK(values.get("primary") == Value("/AC/1"));
    CHECK(values.get("networks").items()[0].get("id") == Value("Home"));
    CHECK(values.get("links").items()[0].get("device") == Value("wlan0"));
    CHECK(values.get("links").items()[0].get("addresses").items().empty());
    CHECK(values.get("rx_rate").is_null());
}

TEST_CASE("a join without a needed password rejects with the reason", "[services][network]") {
    Faked f;
    CHECK(f.settle("join_network", {Value("Cafe")}) == "network: join: needs a password");
    CHECK(f.settle("join_network", {Value("Cafe"), joined_with("pw")}).empty());
    const std::vector<Request> expected = {Request::join("Cafe", std::nullopt),
                                           Request::join("Cafe", "pw")};
    CHECK(f.fake->take_requests() == expected);
    CHECK_THAT(f.settle("nope", {}), Catch::Matchers::ContainsSubstring("no method 'nope'"));
    CHECK_THAT(f.settle("join_network", {}), Catch::Matchers::ContainsSubstring("must be an id"));
}

TEST_CASE("forgetting asks by ssid and rejects a network not saved", "[services][network]") {
    Faked f;
    CHECK(f.settle("forget_network", {Value("Cafe")}) == "network: forget: not saved");
    CHECK(f.fake->take_requests() == std::vector{Request::forget("Cafe")});
}

TEST_CASE("links and profiles are (de)activated through their feed", "[services][network]") {
    Faked f;
    auto with_profile = snapshot();
    with_profile.connections = {Profile{.id = "u-a", .name = "A", .kind = "vpn", .active = true},
                                Profile{.id = "u-b", .name = "B", .kind = "vpn", .active = false}};
    f.fake->set(with_profile);
    CHECK(f.settle("activate_profile", {Value("u-b")}).empty());
    CHECK(f.settle("deactivate_profile", {Value("u-a")}).empty());
    CHECK(f.settle("deactivate_link", {Value("/AC/1")}).empty());
    CHECK(f.settle("activate_profile", {Value("missing")}) == "network: activate: no such profile");
    CHECK(f.settle("scan", {}).empty());
    CHECK(f.service->published()->values().get("primary").is_null());
}

TEST_CASE("the radio is written through the setter", "[services][network]") {
    Faked f;
    f.service->write(std::nullopt, Value(), "wifi_enabled", Value(false));
    f.scheduler.run_until_idle();
    CHECK(f.fake->take_requests() == std::vector{Request::set_wifi(false)});
    CHECK_THROWS_AS(f.service->write(std::nullopt, Value(), "wifi_enabled", Value("off")),
                    HostError);
    CHECK_THROWS_AS(f.service->write(std::nullopt, Value(), "state", Value("x")), HostError);
    CHECK_THROWS_AS(f.service->write("links", Value("x"), "wifi_enabled", Value(true)), HostError);
}

TEST_CASE("requests are described as the tests spell them", "[services][network]") {
    CHECK(describe(Request::set_wifi(false)) == "SetWifi(false)");
    CHECK(describe(Request::scan()) == "Scan");
    CHECK(describe(Request::join("Cafe", std::nullopt)) ==
          "Join { ssid: \"Cafe\", password: None }");
    CHECK(describe(Request::join("Cafe", "pw")) ==
          "Join { ssid: \"Cafe\", password: Some(\"pw\") }");
    CHECK(describe(Request::forget("Cafe")) == "Forget(\"Cafe\")");
    CHECK(describe(Request::deactivate("/AC/1")) == "Deactivate(\"/AC/1\")");
    CHECK(describe(Request::activate("u")) == "Activate(\"u\")");
    CHECK(describe(Request::deactivate_profile("u")) == "DeactivateProfile(\"u\")");
}
