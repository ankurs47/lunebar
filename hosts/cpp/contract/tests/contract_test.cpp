#include "lunebar/contract/convert.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"
#include "lunebar/contract/generated/host_models.hpp"
#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/contract/resource.hpp"
#include "lunebar/contract/value.hpp"

#include <catch2/catch_test_macros.hpp>
#include <quickjs.h>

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
    REQUIRE(args.string_map(4) ==
            std::vector<std::pair<std::string, std::string>>{{"k1", "v1"}, {"k2", "v2"}});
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

TEST_CASE("Pinned quickjs-ng subproject initializes and shuts down cleanly", "[engine][quickjs]") {
    JSRuntime* rt = JS_NewRuntime();
    REQUIRE(rt != nullptr);
    JSContext* ctx = JS_NewContext(rt);
    REQUIRE(ctx != nullptr);

    const char* code = "40 + 2";
    JSValue val = JS_Eval(ctx, code, 6, "<test>", JS_EVAL_TYPE_GLOBAL);
    REQUIRE_FALSE(JS_IsException(val));
    std::int32_t out = 0;
    REQUIRE(JS_ToInt32(ctx, &out, val) == 0);
    REQUIRE(out == 42);

    JS_FreeValue(ctx, val);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
}
