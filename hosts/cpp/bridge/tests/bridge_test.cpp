#include "lunebar/bridge/generated/host_bindings.hpp"
#include "lunebar/bridge/resource.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>
#include <quickjs.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using namespace lunebar::core;
using namespace lunebar::bridge;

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
                                        std::span<const Value>, generated::EventEmitter)>>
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

    void register_subscription(std::string_view name,
                               std::move_only_function<std::unique_ptr<Resource>(
                                   std::span<const Value>, generated::EventEmitter)>
                                   fn) {
        subs.emplace(std::string(name), std::move(fn));
    }
};

struct FakeTimeHandlers final : generated::time::Handlers {
    int& live_counter;
    explicit FakeTimeHandlers(int& counter) : live_counter(counter) {}

    Value format_time(std::string format, std::int64_t unix_us,
                      std::optional<std::string> timezone) override {
        return Value(format + "@" + std::to_string(unix_us) + "/" + timezone.value_or("local"));
    }

    std::unique_ptr<Resource> timeout(std::int64_t ms, bool /*coarse*/,
                                      generated::EventEmitter events) override {
        events.emit("ended", Value(ms));
        return std::make_unique<CountingResource>(live_counter);
    }

    std::unique_ptr<Resource> idle(std::string /*priority*/,
                                   generated::EventEmitter events) override {
        events.emit("ended", Value{});
        return std::make_unique<CountingResource>(live_counter);
    }

    std::unique_ptr<Resource> resumes(generated::EventEmitter /*events*/) override {
        return std::make_unique<CountingResource>(live_counter);
    }
};

} // namespace

TEST_CASE("ResourceTable manages handle lifetimes and returns to zero", "[bridge][resource]") {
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

TEST_CASE("Generated host_bindings register and validate wire arguments", "[bridge][schema]") {
    int live = 0;
    FakeTimeHandlers handlers(live);
    FakeRegistrar reg;
    generated::time::register_handlers(reg, handlers);

    REQUIRE(reg.fns.contains("format_time"));
    REQUIRE(reg.subs.contains("timeout"));
    REQUIRE(reg.subs.contains("idle"));
    REQUIRE(reg.subs.contains("resumes"));

    const std::vector<Value> fmt_args = {Value("%H:%M"), Value(std::int64_t{1000}), Value("UTC")};
    REQUIRE(reg.fns.at("format_time")(fmt_args).as_str() == "%H:%M@1000/UTC");

    std::string emitted_kind;
    Value emitted_payload;
    generated::EventEmitter emitter{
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

    // Invalid argument type throws ErrorKind::Invalid naming the host function.
    const std::vector<Value> bad_args = {Value("not-a-number")};
    REQUIRE_THROWS_AS(reg.subs.at("timeout")(bad_args, generated::EventEmitter{}), Error);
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
