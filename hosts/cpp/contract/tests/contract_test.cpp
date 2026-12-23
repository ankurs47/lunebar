#include "lunebar/contract/convert.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"
#include "lunebar/contract/generated/host_models.hpp"
#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/contract/list_diff.hpp"
#include "lunebar/contract/resource.hpp"
#include "lunebar/contract/value.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using namespace lunebar::contract;
using lunebar::core::Error;
using lunebar::core::Task;

namespace {

struct CountingResource final : Resource {
    explicit CountingResource(int& counter) : counter_(counter) { ++counter_; }
    ~CountingResource() override { --counter_; }
    [[nodiscard]] std::string_view kind() const noexcept override { return "counting"; }

    int& counter_;
};

struct FakeRegistrar {
    std::unordered_map<std::string, std::move_only_function<Value(std::span<const Value>)>> fns;
    std::unordered_map<
        std::string, std::move_only_function<Task<Value>(std::span<const Value>, std::stop_token)>>
        reqs;
    std::unordered_map<std::string, std::move_only_function<std::unique_ptr<Resource>(
                                        std::span<const Value>, bindings::EventEmitter)>>
        subs;

    void register_function(std::string_view name,
                           std::move_only_function<Value(std::span<const Value>)> fn) {
        fns.emplace(std::string(name), std::move(fn));
    }

    void register_request(
        std::string_view name,
        std::move_only_function<Task<Value>(std::span<const Value>, std::stop_token)> fn) {
        reqs.emplace(std::string(name), std::move(fn));
    }

    void
    register_subscription(std::string_view name,
                          std::move_only_function<std::unique_ptr<Resource>(std::span<const Value>,
                                                                            bindings::EventEmitter)>
                              fn) {
        subs.emplace(std::string(name), std::move(fn));
    }
};

struct FakeTimeHandlers final : bindings::time::Handlers {
    int& live_counter;
    explicit FakeTimeHandlers(int& counter) : live_counter(counter) {}

    Value format_time(std::string format, std::int64_t unix_us,
                      std::optional<std::string> timezone) override {
        return {format + "@" + std::to_string(unix_us) + "/" + timezone.value_or("local")};
    }

    std::unique_ptr<Resource> timeout(std::int64_t ms, bool /*coarse*/,
                                      bindings::EventEmitter events) override {
        events.emit("ended", Value(ms));
        return std::make_unique<CountingResource>(live_counter);
    }

    std::unique_ptr<Resource> idle(std::string /*priority*/,
                                   bindings::EventEmitter events) override {
        events.emit("ended", Value{});
        return std::make_unique<CountingResource>(live_counter);
    }

    std::unique_ptr<Resource> resumes(bindings::EventEmitter /*events*/) override {
        return std::make_unique<CountingResource>(live_counter);
    }
};

} // namespace

TEST_CASE("HostError maps kinds to JS error names and translates core::Error",
          "[contract][error]") {
    const HostError e1 = HostError::invalid("bad argument");
    REQUIRE(e1.js_name() == "TypeError");
    REQUIRE(e1.reason() == "Bad argument");

    const HostError e2 = HostError::pick("syntax error");
    REQUIRE(e2.js_name() == "PickError");

    const HostError from_cancel = HostError::from_core(Error::cancelled());
    REQUIRE(from_cancel.kind() == HostErrorKind::Cancelled);
    REQUIRE(from_cancel.js_name() == "AbortError");

    const HostError from_timeout = HostError::from_core(Error::timed_out());
    REQUIRE(from_timeout.kind() == HostErrorKind::Failed);
    REQUIRE(from_timeout.reason() == "Timed out");

    const Value obj = error_to_value(HostError::failed("connection refused", "Offline"));
    REQUIRE(obj.get("name").as_str() == "Error");
    REQUIRE(obj.get("message").as_str() == "connection refused");
    REQUIRE(obj.get("reason").as_str() == "Offline");
}

TEST_CASE("reject_nul names the argument and passes text without NUL", "[contract][host_error]") {
    CHECK_NOTHROW(reject_nul("a label", "a name"));
    try {
        reject_nul(std::string("a\0b", 3), "a name");
        FAIL("a NUL was accepted");
    } catch (const HostError& error) {
        CHECK(error.kind() == HostErrorKind::Invalid);
        CHECK(std::string(error.what()) == "a name can't hold a NUL character");
    }
}

TEST_CASE("Value conversions, key order, and Args validation", "[contract][value]") {
    const Value obj = Value::object({
        {"first", Value(1)},
        {"second", Value(2.0)},
        {"frac", Value(3.5)},
        {"huge", Value(1e20)},
        {"json", Value::json("{\"ok\":true}")},
    });

    REQUIRE(obj.as_object()->size() == 5);
    REQUIRE((*obj.as_object())[0].first == "first");
    REQUIRE((*obj.as_object())[1].first == "second");
    REQUIRE(obj.get("first").as_i64() == 1);
    REQUIRE(obj.get("second").as_i64() == 2);
    REQUIRE(!obj.get("frac").as_i64().has_value());
    REQUIRE(!obj.get("huge").as_i64().has_value());
    REQUIRE(obj.get("json").as_json() == "{\"ok\":true}");
    REQUIRE(obj.get("missing").is_null());

    const std::vector<Value> raw = {
        Value(std::uint32_t{42}),
        Value("hello"),
        Value{},
        Value::array({Value("a"), Value("b")}),
        Value::object({{"k1", Value("v1")}, {"k2", Value("v2")}}),
        Value::object({{"ok", Value("v1")}, {"bad", Value(123)}}),
    };
    const Args args("demo", raw);
    REQUIRE(args.u32(0) == 42);
    REQUIRE(args.string(1) == "hello");
    REQUIRE(!args.opt_string(2).has_value());
    REQUIRE(args.strings(3) == std::vector<std::string>{"a", "b"});
    REQUIRE(args.string_map(4) == lunebar::core::StringPairs{{"k1", "v1"}, {"k2", "v2"}});
    REQUIRE_THROWS_AS(args.string_map(5), HostError);
    REQUIRE_THROWS_AS(args.string(0), HostError);
}

TEST_CASE("ResourceTable manages handle lifetimes and returns to zero", "[contract][resource]") {
    ResourceTable table;
    int live = 0;

    const HandleId h1 = table.insert(std::make_unique<CountingResource>(live));
    const HandleId h2 = table.insert(std::make_unique<CountingResource>(live));
    REQUIRE(h1 != 0);
    REQUIRE(h2 != 0);
    REQUIRE(h1 != h2);
    REQUIRE(table.live_count() == 2);
    REQUIRE(live == 2);
    REQUIRE(table.get_as<CountingResource>(h1) != nullptr);
    REQUIRE(table.get(0) == nullptr);

    REQUIRE(table.free(h1));
    REQUIRE_FALSE(table.free(h1));
    REQUIRE(table.live_count() == 1);
    REQUIRE(live == 1);

    table.clear();
    REQUIRE(table.live_count() == 0);
    REQUIRE(live == 0);
}

TEST_CASE("ResourceTable resources may free other handles when destroyed", "[contract][resource]") {
    struct Parent final : Resource {
        Parent(ResourceTable& table, HandleId child) : table_(table), child_(child) {}
        ~Parent() override { (void)table_.free(child_); }
        [[nodiscard]] std::string_view kind() const noexcept override { return "parent"; }

        ResourceTable& table_;
        HandleId child_;
    };

    {
        // Destroying the table without clear() is just as safe.
        int live = 0;
        {
            ResourceTable table;
            const HandleId child = table.insert(std::make_unique<CountingResource>(live));
            (void)table.insert(std::make_unique<Parent>(table, child));
        }
        REQUIRE(live == 0);
    }

    for (const bool clear_all : {false, true}) {
        ResourceTable table;
        int live = 0;
        const HandleId child = table.insert(std::make_unique<CountingResource>(live));
        const HandleId parent = table.insert(std::make_unique<Parent>(table, child));
        if (clear_all) {
            table.clear();
        } else {
            REQUIRE(table.free(parent));
        }
        REQUIRE(live == 0);
    }
}

TEST_CASE("Schema-generated host and service C++ models round-trip cleanly", "[contract][schema]") {
    REQUIRE(models::kContractVersion == "0.1.0");
    REQUIRE(models::kAllHostFunctions.size() == 100);
    REQUIRE(models::kEngineFunctions.size() == 2);

    models::Inspected child;
    child.id = 7;
    child.type = "label";
    child.classes = {"clock"};
    child.visible = true;
    child.sensitive = true;
    child.text = "12:00";
    child.cell = models::Inspected::Cell{1.0, 0.0, 2.0};

    models::Inspected root;
    root.type = "box";
    root.visible = true;
    root.sensitive = true;
    root.children.push_back(child);

    const Value encoded = models::to_value(root);
    const auto decoded = from_value_as<models::Inspected>(encoded, "Inspected");
    REQUIRE(decoded == root);

    models::HttpRequest req;
    req.method = "GET";
    req.url = "https://example.invalid";
    req.headers = {{"accept", "application/json"}};
    req.timeout = 5.0;
    const Value req_val = models::to_value(req);
    REQUIRE(req_val.get("body").is_null());
    REQUIRE(from_value_as<models::HttpRequest>(req_val, "HttpRequest") == req);

    services::AudioDevice dev;
    dev.id = "sink.0";
    dev.name = "Headphones";
    dev.default_ = true;
    dev.ports.push_back(services::AudioPort{"p0", "Analog", true, std::string("headphones")});
    const Value dev_val = services::to_value(dev);
    REQUIRE(dev_val.get("default").as_bool() == true);
    REQUIRE(dev_val.get("short_name").is_null());
    // Absent optionals stay as null keys so JS items keep a signal for every field.
    const auto has_key = [&](std::string_view key) {
        return std::ranges::any_of(*dev_val.as_object(),
                                   [&](const auto& entry) { return entry.first == key; });
    };
    REQUIRE(has_key("short_name"));
    REQUIRE(has_key("form_factor"));
    REQUIRE(from_value_as<services::AudioDevice>(dev_val, "AudioDevice") == dev);

    REQUIRE(services::to_string(services::BatteryState::NotCharging) == "not_charging");
    REQUIRE(from_value_as<services::BatteryState>(Value("charging"), "BatteryState") ==
            services::BatteryState::Charging);
    REQUIRE(services::tables::kAll.size() == 12);

    // Non-throwing std::expected probing with C++23 monadic chaining.
    const auto ok_state =
        try_from_value<services::BatteryState>(Value("full"), "BatteryState")
            .transform([](services::BatteryState s) { return services::to_string(s); });
    REQUIRE(ok_state.has_value());
    REQUIRE(*ok_state == "full");

    const auto bad_state = try_from_value<services::BatteryState>(Value("bogus"), "BatteryState");
    REQUIRE_FALSE(bad_state.has_value());
    REQUIRE(bad_state.error().kind() == HostErrorKind::Invalid);
}

TEST_CASE("Generated host_bindings register and validate wire arguments", "[contract][bindings]") {
    int live = 0;
    FakeTimeHandlers handlers(live);
    FakeRegistrar reg;
    bindings::time::register_handlers(reg, handlers);

    REQUIRE(reg.fns.contains("format_time"));
    REQUIRE(reg.subs.contains("timeout"));
    REQUIRE(reg.subs.contains("idle"));
    REQUIRE(reg.subs.contains("resumes"));

    const std::vector<Value> fmt_args = {Value("%H:%M"), Value(std::int64_t{1000}), Value("UTC")};
    REQUIRE(reg.fns.at("format_time")(fmt_args).as_str() == "%H:%M@1000/UTC");

    std::string emitted_kind;
    Value emitted_payload;
    bindings::EventEmitter emitter{
        [&](std::string_view kind, Value payload) {
            emitted_kind = std::string(kind);
            emitted_payload = std::move(payload);
        },
    };

    const std::vector<Value> good_args = {Value(std::int64_t{250}), Value(true)};
    {
        auto res = reg.subs.at("timeout")(good_args, std::move(emitter));
        REQUIRE(res != nullptr);
        REQUIRE(live == 1);
        REQUIRE(emitted_kind == "ended");
        REQUIRE(emitted_payload.as_i64() == 250);
    }
    REQUIRE(live == 0);

    const std::vector<Value> bad_args = {Value("not-a-number")};
    REQUIRE_THROWS_AS(reg.subs.at("timeout")(bad_args, bindings::EventEmitter{}), HostError);
}

namespace {

Value list_item(std::string_view id, std::string_view name) {
    return Value::object({{"id", id}, {"name", name}, {"n", 0.5}});
}

Value ids(std::initializer_list<std::string_view> values) {
    ValueArray out;
    for (auto v : values) {
        out.emplace_back(v);
    }
    return Value::array(std::move(out));
}

std::vector<Value> numbered_items(std::int64_t count) {
    std::vector<Value> items;
    items.reserve(static_cast<std::size_t>(count));
    for (std::int64_t i = 0; i < count; ++i) {
        items.push_back(Value::object({{"id", i}, {"v", i}}));
    }
    return items;
}

} // namespace

TEST_CASE("diff_list: no change, changed fields only, and moves", "[contract][list_diff]") {
    REQUIRE_FALSE(diff_list({}, {}));
    const std::vector<Value> same{list_item("1", "a")};
    REQUIRE_FALSE(diff_list(same, same));

    const std::vector<Value> before{list_item("1", "a"), list_item("2", "b")};
    const std::vector<Value> edited{list_item("1", "a"), list_item("2", "c")};
    const auto change = diff_list(before, edited);
    REQUIRE(change);
    REQUIRE(change->get("update") == Value::array({Value::object({{"id", "2"}, {"name", "c"}})}));
    REQUIRE(change->get("add") == Value::array());
    REQUIRE(change->get("order").is_null());

    const std::vector<Value> swapped{list_item("2", "b"), list_item("1", "a")};
    REQUIRE(diff_list(before, swapped)->get("order") == ids({"2", "1"}));

    const std::vector<Value> replaced{list_item("3", "c"), list_item("1", "a")};
    const auto membership = diff_list(before, replaced);
    REQUIRE(membership->get("add") == Value::array({list_item("3", "c")}));
    REQUIRE(membership->get("remove") == ids({"2"}));
    REQUIRE(membership->get("order") == ids({"3", "1"}));
}

TEST_CASE("diff_list: fields in another order compare by name", "[contract][list_diff]") {
    const std::vector<Value> before{
        Value::object({{"id", "1"}, {"a", 1}, {"b", 2}}),
    };
    const std::vector<Value> after{
        Value::object({{"id", "1"}, {"b", 3}, {"a", 1}}),
    };
    REQUIRE(diff_list(before, after)->get("update") ==
            Value::array({Value::object({{"id", "1"}, {"b", 3}})}));
}

TEST_CASE("diff_list: long lists match like short ones", "[contract][list_diff]") {
    auto list = [](std::string_view name) {
        std::vector<Value> items;
        items.reserve(20);
        for (int i = 0; i < 20; ++i) {
            items.push_back(list_item(std::to_string(i), i == 13 ? name : "x"));
        }
        return items;
    };
    const auto change = diff_list(list("a"), list("b"));
    REQUIRE(change->get("update") == Value::array({Value::object({{"id", "13"}, {"name", "b"}})}));
    REQUIRE(change->get("order").is_null());

    auto shorter = list("a");
    shorter.erase(shorter.begin() + 3);
    REQUIRE(diff_list(list("a"), shorter)->get("remove") == ids({"3"}));
}

TEST_CASE("diff_list: numeric and repeated ids, the first wins", "[contract][list_diff]") {
    const auto old_items = numbered_items(20);
    auto new_items = old_items;
    new_items.push_back(Value::object({{"id", 7}, {"v", -1}}));
    // The repeat of id 7 matches the first item 7 (unchanged value 7 vs -1 -> an update).
    const auto change = diff_list(old_items, new_items);
    REQUIRE(change);
    REQUIRE(change->get("add") == Value::array());
    REQUIRE(change->get("update") == Value::array({Value::object({{"id", 7}, {"v", -1}})}));
}

TEST_CASE("diff_list: 7 and 7.0 are the same id, short and indexed", "[contract][list_diff]") {
    for (const std::int64_t count : {3, 20}) {
        const auto old_items = numbered_items(count);
        auto new_items = old_items;
        new_items[2] = Value::object({{"id", 2.0}, {"v", std::int64_t{2}}});
        REQUIRE_FALSE(diff_list(old_items, new_items));
        // And the other way round.
        REQUIRE_FALSE(diff_list(new_items, old_items));
    }
}

TEST_CASE("same_value compares at any depth, whole floats equal integers",
          "[contract][list_diff]") {
    auto nested = [](double v) { return Value::object({{"a", Value::array({Value(v)})}}); };
    REQUIRE(same_value(nested(1.0), nested(1.0)));
    REQUIRE_FALSE(same_value(nested(0.5), nested(1.0)));
    REQUIRE_FALSE(same_value(Value::array(), Value::array({Value(nullptr)})));
    REQUIRE(same_value(Value(std::int64_t{50}), Value(50.0)));
    REQUIRE_FALSE(same_value(Value(std::int64_t{50}), Value(50.5)));
}

TEST_CASE("ResourceTable counts live handles by kind and take removes without destroying",
          "[contract][resource]") {
    struct Named final : Resource {
        explicit Named(std::string_view name) : name_(name) {}
        [[nodiscard]] std::string_view kind() const noexcept override { return name_; }
        std::string_view name_;
    };
    ResourceTable table;
    const HandleId a = table.insert(std::make_unique<Named>("timers"));
    (void)table.insert(std::make_unique<Named>("timers"));
    (void)table.insert(std::make_unique<Named>("tokens"));
    const auto counts = table.counts();
    REQUIRE(counts.size() == 2);
    CHECK(counts.at("timers") == 2);
    CHECK(counts.at("tokens") == 1);

    auto taken = table.take(a);
    REQUIRE(taken != nullptr);
    CHECK(table.get(a) == nullptr);
    CHECK(table.take(a) == nullptr);
    CHECK(table.live_count() == 2);

    const HandleId reserved = table.reserve();
    CHECK(reserved != 0);
    CHECK(table.get(reserved) == nullptr);
    table.put(reserved, std::move(taken));
    CHECK(table.get(reserved) != nullptr);
}
