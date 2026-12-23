#include "lunebar/services/published.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>

using namespace lunebar;
using contract::Value;
using contract::services::FieldKind;
using contract::services::FieldSpec;
using contract::services::ServiceTable;

namespace {

constexpr std::array<FieldSpec, 4> kFields = {{
    {"name", FieldKind::Constant, "", "", false},
    {"level", FieldKind::Value, "", "", false},
    {"items", FieldKind::List, "", "", false},
    {"current", FieldKind::Item, "items", "", false},
}};
constexpr ServiceTable kTable = {"test", kFields, {}, {}};

std::vector<Value> values(std::string name, std::int64_t level,
                          std::initializer_list<const char*> ids, Value current = {}) {
    contract::ValueArray items;
    for (const char* id : ids) {
        items.push_back(Value::object({{"id", Value(id)}}));
    }
    return {Value(std::move(name)), Value(level), Value::array(std::move(items)),
            std::move(current)};
}

struct Recorded {
    std::shared_ptr<services::Published> published;
    std::vector<Value> log;
    services::Subscription subscription;

    explicit Recorded(std::shared_ptr<services::Published> source)
        : published(std::move(source)),
          subscription(
              published->subscribe([this](const Value& update) { log.push_back(update); })) {}
};

} // namespace

TEST_CASE("a snapshot is one update with only what changed", "[services][published]") {
    Recorded watch(services::Published::make_ready(kTable, values("a", 1, {"1"})));
    watch.published->publish(values("b", 1, {"1"}));
    CHECK(watch.log.empty()); // constants and equal values send nothing

    watch.published->publish(values("b", 2, {"1", "2"}, Value("2")));
    REQUIRE(watch.log.size() == 1);
    const auto& update = watch.log[0];
    REQUIRE(update.get("lists").items().size() == 1);
    CHECK(update.get("lists").items()[0].get("field") == Value("items"));
    CHECK(update.get("values").get("level") == Value(std::int64_t{2}));
    CHECK(update.get("values").get("current") == Value("2"));
    CHECK(update.get("values").get("name").is_null()); // constants never change
}

TEST_CASE("the first snapshot is sent even when nothing changed", "[services][published]") {
    Recorded watch(services::Published::make(kTable, values("a", 1, {})));
    CHECK_FALSE(watch.published->is_ready());
    watch.published->publish(values("a", 1, {}));
    watch.published->publish(values("a", 1, {}));
    CHECK(watch.published->is_ready());
    REQUIRE(watch.log.size() == 1); // only the first
    CHECK(watch.log[0].get("lists").items().empty());
    CHECK(watch.log[0].get("values").as_object()->empty());
}

TEST_CASE("the first snapshot sends what a refresh changed for early readers",
          "[services][published]") {
    Recorded watch(services::Published::make(kTable, values("a", 1, {})));
    watch.published->refresh(values("a", 5, {}));
    CHECK_FALSE(watch.published->is_ready());
    CHECK(watch.log.empty()); // a refresh sends nothing
    watch.published->publish(values("a", 5, {}));
    REQUIRE(watch.log.size() == 1);
    CHECK(watch.log[0].get("values").get("level") == Value(std::int64_t{5}));
}

TEST_CASE("a refresh back to the neutral value is still sent to early readers",
          "[services][published]") {
    Recorded watch(services::Published::make(kTable, values("a", 1, {})));
    watch.published->refresh(values("a", 5, {}));
    watch.published->refresh(values("a", 1, {}));
    watch.published->publish(values("a", 1, {}));
    REQUIRE(watch.log.size() == 1);
    CHECK(watch.log[0].get("values").get("level") == Value(std::int64_t{1}));
}

TEST_CASE("a refresh after the first snapshot is a publish", "[services][published]") {
    Recorded watch(services::Published::make_ready(kTable, values("a", 1, {})));
    watch.published->refresh(values("a", 2, {}));
    REQUIRE(watch.log.size() == 1);
    CHECK(watch.log[0].get("values").get("level") == Value(std::int64_t{2}));
}

TEST_CASE("dropping the subscription unsubscribes", "[services][published]") {
    const auto published = services::Published::make_ready(kTable, values("a", 1, {}));
    std::vector<Value> log;
    auto subscription = std::make_optional(
        published->subscribe([&log](const Value& update) { log.push_back(update); }));
    CHECK(published->subscriber_count() == 1);
    subscription.reset();
    CHECK(published->subscriber_count() == 0);
    published->publish(values("a", 2, {}));
    CHECK(log.empty());
}

TEST_CASE("a subscription outlives the published values it follows", "[services][published]") {
    std::optional<services::Subscription> subscription;
    {
        const auto published = services::Published::make_ready(kTable, values("a", 1, {}));
        subscription = published->subscribe([](const Value&) {});
    }
    subscription.reset(); // nothing to unsubscribe from, and no crash
}

TEST_CASE("a subscriber may unsubscribe while it handles an update", "[services][published]") {
    const auto published = services::Published::make_ready(kTable, values("a", 1, {}));
    std::optional<services::Subscription> subscription;
    int calls = 0;
    subscription = published->subscribe([&](const Value&) {
        ++calls;
        subscription.reset();
    });
    published->publish(values("a", 2, {}));
    published->publish(values("a", 3, {}));
    CHECK(calls == 1);
}

TEST_CASE("a subscriber that another dropped during an update is not called",
          "[services][published]") {
    const auto published = services::Published::make_ready(kTable, values("a", 1, {}));
    std::optional<services::Subscription> second;
    int second_calls = 0;
    const auto first = published->subscribe([&](const Value&) { second.reset(); });
    second = published->subscribe([&](const Value&) { ++second_calls; });
    published->publish(values("a", 2, {}));
    CHECK(second_calls == 0);
}

TEST_CASE("values are by field name", "[services][published]") {
    const auto published = services::Published::make(kTable, values("a", 1, {}));
    CHECK(published->values().get("level") == Value(std::int64_t{1}));
    CHECK(published->values().get("name") == Value("a"));
}
