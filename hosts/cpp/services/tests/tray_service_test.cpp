#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/tray/fake.hpp"
#include "lunebar/services/tray/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::services::tray;
using namespace std::chrono_literals;
using contract::HostError;
using contract::Value;

namespace {

MenuEntry entry(int id, std::string label, std::vector<MenuEntry> children = {}) {
    MenuEntry made;
    made.id = id;
    made.label = std::move(label);
    made.submenu = !children.empty();
    made.children = std::move(children);
    return made;
}

Item item(std::string id) {
    Item made;
    made.id = std::move(id);
    made.has_menu = true;
    return made;
}

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>();
    std::shared_ptr<TrayService> service = TrayService::make(scheduler, fake);

    Faked() {
        fake->set_menus({{"a/x", {entry(1, "More", {entry(2, "Quit")})}}});
        fake->set({.available = true, .items = {item("a/x"), item("b/x")}});
        fake->set_inert({"b/x"});
    }

    // How an async method ended: its error text, or empty; its value in `value`.
    std::string settle(std::string method, contract::ValueArray args, Value& value) {
        core::TaskScope scope;
        auto outcome = std::make_shared<std::pair<std::string, Value>>("pending", Value());
        scope.spawn(
            [](std::shared_ptr<TrayService> each, std::string name, contract::ValueArray given,
               std::shared_ptr<std::pair<std::string, Value>> out) -> core::Task<void> {
                try {
                    out->second = co_await each->call_async(std::move(name), std::move(given), {});
                    out->first = "";
                } catch (const HostError& error) {
                    out->first = error.what();
                }
            },
            service, std::move(method), std::move(args), outcome);
        scheduler.run_until_idle();
        scheduler.advance(std::chrono::milliseconds::zero());
        scheduler.run_until_idle();
        value = outcome->second;
        return outcome->first;
    }

    std::string settle(std::string method, contract::ValueArray args) {
        Value ignored;
        return settle(std::move(method), std::move(args), ignored);
    }

    // What a sync method says, and the requests it made.
    std::vector<Request> call(std::string_view method, std::vector<Value> args) {
        (void)service->call(method, args);
        scheduler.run_until_idle();
        return fake->take_requests();
    }
};

} // namespace

TEST_CASE("the items and whether the bar is a host are published", "[services][tray]") {
    Faked f;
    const auto values = f.service->published()->values();
    CHECK(values.get("available") == Value(true));
    const auto items = values.get("items").items();
    REQUIRE(items.size() == 2);
    CHECK(items[0].get("id") == Value("a/x"));
    CHECK(items[0].get("status") == Value("active"));
    CHECK(items[0].get("has_menu") == Value(true));
    CHECK(items[0].get("title") == Value());
}

TEST_CASE("the backend is followed for good, and a swapped out one is stopped",
          "[services][tray]") {
    Faked f;
    CHECK(f.fake->following());
    const auto next = std::make_shared<FakeBackend>();
    f.service->use_backend(next);
    CHECK_FALSE(f.fake->following());
    CHECK(next->following());
}

TEST_CASE("its feed can be acquired by a reader", "[services][tray]") {
    Faked f;
    CHECK(f.service->feeds()->acquire("tray").has_value());
}

TEST_CASE("sync methods send a request", "[services][tray]") {
    Faked f;
    CHECK(f.call("secondary_activate_item", {Value("a/x")}) ==
          std::vector{Request::secondary_activate("a/x")});
    CHECK(f.call("scroll_item", {Value("a/x"), Value("up")}) ==
          std::vector{Request::scroll("a/x", -1, true)});
    CHECK(f.call("scroll_item", {Value("a/x"), Value("right")}) ==
          std::vector{Request::scroll("a/x", 1, false)});
    CHECK(f.call("click_menu", {Value("a/x"), Value(std::int64_t{5})}) ==
          std::vector{Request::click_menu("a/x", 5)});
}

TEST_CASE("sync methods refuse what they can't send", "[services][tray]") {
    Faked f;
    CHECK_THROWS_AS(f.service->call("scroll_item", {}), HostError);
    CHECK_THROWS_AS(f.service->call("scroll_item", std::vector{Value("a/x"), Value("sideways")}),
                    HostError);
    CHECK_THROWS_AS(f.service->call("click_menu", std::vector{Value("a/x")}), HostError);
    CHECK_THROWS_AS(f.service->call("nope", std::vector{Value("a/x")}), HostError);
    CHECK(f.fake->take_requests().empty());
}

TEST_CASE("activating answers whether the item has a primary action", "[services][tray]") {
    Faked f;
    Value value;
    CHECK(f.settle("activate_item", {Value("a/x")}, value).empty());
    CHECK(value == Value(true));
    CHECK(f.settle("activate_item", {Value("b/x")}, value).empty());
    CHECK(value == Value(false));
    CHECK(f.fake->take_requests() ==
          std::vector{Request::activate("a/x"), Request::activate("b/x")});
}

TEST_CASE("a menu is read, or its submenu", "[services][tray]") {
    Faked f;
    Value value;
    CHECK(f.settle("menu_of", {Value("a/x")}, value).empty());
    const auto root = value.items();
    REQUIRE(root.size() == 1);
    CHECK(root[0].get("label") == Value("More"));
    CHECK(root[0].get("submenu") == Value(true));
    CHECK(root[0].get("children").items().size() == 1);
    CHECK(f.settle("menu_of", {Value("a/x"), Value(std::int64_t{1})}, value).empty());
    REQUIRE(value.items().size() == 1);
    CHECK(value.items()[0].get("label") == Value("Quit"));
    CHECK(f.settle("menu_of", {Value("a/x"), Value()}, value).empty());
    CHECK(value.items().size() == 1);
}

TEST_CASE("a menu that isn't there is a failed action", "[services][tray]") {
    Faked f;
    CHECK_THAT(f.settle("menu_of", {Value("b/x")}),
               Catch::Matchers::ContainsSubstring("it has no menu"));
    CHECK_THAT(f.settle("menu_of", {Value("a/x"), Value("one")}),
               Catch::Matchers::ContainsSubstring("an entry's id"));
    CHECK_THAT(f.settle("menu_of", {}), Catch::Matchers::ContainsSubstring("tray"));
}

TEST_CASE("an unknown async method is refused", "[services][tray]") {
    Faked f;
    CHECK_THAT(f.settle("nope", {Value("a/x")}), Catch::Matchers::ContainsSubstring("no method"));
}

TEST_CASE("a swapped out service and backend are freed", "[services][tray]") {
    auto scheduler = std::make_unique<testing::FakeScheduler>();
    auto fake = std::make_shared<FakeBackend>();
    auto service = TrayService::make(*scheduler, fake);
    const std::weak_ptr<TrayService> weak_service = service;
    const std::weak_ptr<FakeBackend> weak_fake = fake;
    fake.reset();
    service->use_backend(std::make_shared<FakeBackend>());
    CHECK(weak_fake.expired());
    service.reset();
    CHECK(weak_service.expired());
}
