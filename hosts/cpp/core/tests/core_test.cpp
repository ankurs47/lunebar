#include "lunebar/core/assert.hpp"
#include "lunebar/core/convert.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/generated/host_models.hpp"
#include "lunebar/core/generated/service_tables.hpp"
#include "lunebar/core/primitives.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/value.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

using namespace std::chrono_literals;
using namespace lunebar::core;
using lunebar::testing::FakeScheduler;

TEST_CASE("Error kinds, reasons, and c_boundary translation", "[core][error]") {
    const Error e1 = Error::invalid("bad argument");
    REQUIRE(e1.kind() == ErrorKind::Invalid);
    REQUIRE(e1.js_name() == "TypeError");
    REQUIRE(e1.reason() == "Bad argument");

    const Error e2 = Error::failed("connection refused", "Offline");
    REQUIRE(e2.js_name() == "Error");
    REQUIRE(e2.reason() == "Offline");

    const Value obj = error_to_value(e2);
    REQUIRE(obj.get("name").as_str() == "Error");
    REQUIRE(obj.get("message").as_str() == "connection refused");
    REQUIRE(obj.get("reason").as_str() == "Offline");

    ErrorKind caught_kind = ErrorKind::Invalid;
    std::string caught_msg;
    const int res = c_boundary([]() -> int { throw std::runtime_error("boom"); },
                               [&](const Error& err) noexcept -> int {
                                   caught_kind = err.kind();
                                   caught_msg = err.what();
                                   return -1;
                               });
    REQUIRE(res == -1);
    REQUIRE(caught_kind == ErrorKind::Failed);
    REQUIRE(caught_msg == "boom");

    const int unknown_res = c_boundary(
        []() -> int { throw 42; },
        [](const Error& err) noexcept -> int { return err.kind() == ErrorKind::Failed ? -2 : 0; });
    REQUIRE(unknown_res == -2);
}

TEST_CASE("Value conversions, key order, and Args validation", "[core][value]") {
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

    // Transparent lookup without allocating a temporary std::string.
    std::unordered_map<std::string, int, StringHash, std::equal_to<>> map;
    map.emplace("alpha", 7);
    REQUIRE(map.find(std::string_view("alpha"))->second == 7);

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
    REQUIRE_THROWS_AS(args.string_map(5), Error);
    REQUIRE_THROWS_AS(args.string(0), Error);
}

TEST_CASE("FakeScheduler fires timers in deterministic virtual time", "[core][scheduler]") {
    FakeScheduler sched;
    std::vector<int> order;

    (void)sched.after(50ms, [&]() { order.push_back(2); });
    const TimerId cancelled = sched.after(20ms, [&]() { order.push_back(99); });
    (void)sched.after(10ms, [&]() {
        order.push_back(1);
        sched.post([&]() { order.push_back(10); });
    });
    sched.cancel_timer(cancelled);

    sched.advance(10ms);
    REQUIRE(order == std::vector<int>{1, 10});
    REQUIRE(sched.pending_timers() == 1);

    sched.advance(40ms);
    REQUIRE(order == std::vector<int>{1, 10, 2});
    REQUIRE(sched.pending_timers() == 0);
}

TEST_CASE("Task, TaskScope, sleep_for, and within timeouts", "[core][task]") {
    FakeScheduler sched;
    TaskScope scope;
    int value = 0;

    auto compute = [](FakeScheduler& s, std::stop_token st) -> Task<int> {
        co_await sleep_for(s, 30ms, st);
        co_return 123;
    };

    scope.spawn([](FakeScheduler& s, std::stop_token st, int& out, auto& fn) -> Task<void> {
        Task<int> child = fn(s, st);
        REQUIRE(child.valid());
        auto awaiter = std::move(child).operator co_await();
        REQUIRE_FALSE(child.valid());
        {
            // Destroying the moved-from Task before awaiting must not destroy the frame.
            const Task<int> sink = std::move(child);
            (void)sink;
        }
        out = co_await awaiter;
    }(sched, scope.stop_token(), value, compute));

    REQUIRE(scope.active_count() == 1);
    sched.advance(29ms);
    REQUIRE(value == 0);
    sched.advance(1ms);
    REQUIRE(value == 123);
    REQUIRE(scope.active_count() == 0);

    // Timeout via within() cancels inner sleep and fails with Failed ("timed out").
    ErrorKind err_kind = ErrorKind::Invalid;
    std::string err_reason;
    scope.spawn(
        [](FakeScheduler& s, std::stop_token st) -> Task<void> {
            co_await within(s, 25ms, st, [&](std::stop_token child_stop) -> Task<void> {
                co_await sleep_for(s, 500ms, child_stop);
            });
        }(sched, scope.stop_token()),
        [&](const Error& err) {
            err_kind = err.kind();
            err_reason = err.reason();
        });

    sched.advance(25ms);
    REQUIRE(err_kind == ErrorKind::Failed);
    REQUIRE(err_reason == "Timed out");
    REQUIRE(scope.active_count() == 0);
    REQUIRE(sched.pending_timers() == 0);
}

TEST_CASE("TaskScope destruction cancels suspended tasks safely (cancel-after-destroy)",
          "[core][task]") {
    FakeScheduler sched;
    ReadyGate gate;
    bool resumed_after_destroy = false;

    {
        TaskScope scope;
        scope.spawn([](FakeScheduler& s, std::stop_token st, bool& flag) -> Task<void> {
            co_await sleep_for(s, 100ms, st);
            flag = true;
        }(sched, scope.stop_token(), resumed_after_destroy));

        scope.spawn(
            [](ReadyGate& g, FakeScheduler& s, std::stop_token st, bool& flag) -> Task<void> {
                co_await g.wait(s, 200ms, st);
                flag = true;
            }(gate, sched, scope.stop_token(), resumed_after_destroy));

        REQUIRE(scope.active_count() == 2);
        // Scope destroyed here while both coroutines are suspended!
    }

    // Pumping queued posts, marking gate ready, and advancing past timer deadlines must not UAF.
    gate.mark_ready();
    sched.advance(500ms);
    REQUIRE_FALSE(resumed_after_destroy);
    REQUIRE(sched.pending_timers() == 0);
}

TEST_CASE("ReadyGate wakes on ready, fails on error, and times out", "[core][primitives]") {
    FakeScheduler sched;
    TaskScope scope;
    ReadyGate gate;

    bool woke = false;
    scope.spawn([](ReadyGate& g, FakeScheduler& s, std::stop_token st, bool& done) -> Task<void> {
        co_await g.wait(s, 100ms, st);
        done = true;
    }(gate, sched, scope.stop_token(), woke));

    sched.advance(10ms);
    REQUIRE_FALSE(woke);
    gate.mark_ready();
    sched.run_until_idle();
    REQUIRE(woke);
    REQUIRE(gate.is_ready());

    ReadyGate slow_gate;
    int timeouts = 0;
    for (int i = 0; i < 5; ++i) {
        scope.spawn(
            [](ReadyGate& g, FakeScheduler& s, std::stop_token st) -> Task<void> {
                co_await g.wait(s, 40ms, st);
            }(slow_gate, sched, scope.stop_token()),
            [&](const Error& err) {
                if (err.kind() == ErrorKind::Failed) {
                    ++timeouts;
                }
            });
    }
    REQUIRE(slow_gate.waiter_count() == 5);
    sched.advance(40ms);
    REQUIRE(timeouts == 5);
    REQUIRE(slow_gate.waiter_count() == 0);

    // Cancelled waits also prune their waiter entries immediately.
    std::stop_source cancel_src;
    scope.spawn([](ReadyGate& g, FakeScheduler& s, std::stop_token st) -> Task<void> {
        co_await g.wait(s, 1000ms, st);
    }(slow_gate, sched, cancel_src.get_token()));
    REQUIRE(slow_gate.waiter_count() == 1);
    cancel_src.request_stop();
    sched.run_until_idle();
    REQUIRE(slow_gate.waiter_count() == 0);

    // Resetting and failing a gate after mark_ready() must not fail already-woken waiters.
    ReadyGate reset_gate;
    bool reset_woke = false;
    bool reset_failed = false;
    scope.spawn(
        [](ReadyGate& g, FakeScheduler& s, std::stop_token st, bool& done) -> Task<void> {
            co_await g.wait(s, 100ms, st);
            done = true;
        }(reset_gate, sched, scope.stop_token(), reset_woke),
        [&](const Error&) { reset_failed = true; });
    reset_gate.mark_ready();
    reset_gate.reset();
    reset_gate.mark_failed(Error::failed("later epoch failure"));
    sched.run_until_idle();
    REQUIRE(reset_woke);
    REQUIRE_FALSE(reset_failed);
}

TEST_CASE("Backoff and diff_keyed_list", "[core][primitives]") {
    Backoff backoff(100ms, 500ms);
    REQUIRE(backoff.next() == 100ms);
    REQUIRE(backoff.next() == 200ms);
    REQUIRE(backoff.next() == 400ms);
    REQUIRE(backoff.next() == 500ms);
    REQUIRE(backoff.next() == 500ms);
    backoff.reset();
    REQUIRE(backoff.next() == 100ms);

    struct Row {
        std::string id;
        int val = 0;
        bool operator==(const Row&) const = default;
    };

    std::vector<Row> prev;
    std::vector<Row> next;
    for (int i = 0; i < 12; ++i) {
        prev.push_back(Row{"id-" + std::to_string(i), i});
    }
    for (int i = 2; i < 14; ++i) {
        next.push_back(Row{"id-" + std::to_string(i), i == 5 ? 99 : i});
    }
    auto diff =
        diff_keyed_list(prev, next, [](const Row& r) -> const std::string& { return r.id; });
    REQUIRE(diff.added.size() == 2);
    REQUIRE(diff.updated.size() == 1);
    REQUIRE(diff.updated[0].id == "id-5");
    REQUIRE(diff.removed == std::vector<std::string>{"id-0", "id-1"});
    REQUIRE(diff.order.size() == 12);
}

TEST_CASE("Schema-generated host and service C++ models round-trip cleanly", "[core][schema]") {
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
}
