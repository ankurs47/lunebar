#include "lunebar/core/async_op.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/core/primitives.hpp"
#include "lunebar/core/process.hpp"
#include "lunebar/core/repeating_timer.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/core/types.hpp"
#include "lunebar/testing/fake_process_executor.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <latch>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace std::chrono_literals;
using namespace lunebar::core;
using lunebar::testing::FakeProcessExecutor;
using lunebar::testing::FakeScheduler;

namespace {

/// A child task that never looks at its stop token.
Task<int> ignores_stop(FakeScheduler& sched) {
    co_await sleep_for(sched, 50ms, std::stop_token{});
    co_return 7;
}

} // namespace

TEST_CASE("Error kinds and c_boundary translation", "[core][error]") {
    const Error e1 = Error::invalid_argument("bad argument");
    REQUIRE(e1.kind() == ErrorKind::InvalidArgument);
    REQUIRE(std::string_view(e1.what()) == "bad argument");

    const Error e2 = Error::failed("connection refused");
    REQUIRE(e2.kind() == ErrorKind::Failed);

    const Error e3 = Error::timed_out();
    REQUIRE(e3.kind() == ErrorKind::TimedOut);
    REQUIRE(std::string_view(e3.what()) == "timed out");

    ErrorKind caught_kind = ErrorKind::InvalidArgument;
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
        // NOLINTNEXTLINE(bugprone-std-exception-baseclass)
        []() -> int { throw 42; },
        [](const Error& err) noexcept -> int { return err.kind() == ErrorKind::Failed ? -2 : 0; });
    REQUIRE(unknown_res == -2);

    // Transparent lookup without allocating a temporary std::string.
    std::unordered_map<std::string, int, StringHash, std::equal_to<>> map;
    map.emplace("alpha", 7);
    REQUIRE(map.find(std::string_view("alpha"))->second == 7);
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
        // NOLINTNEXTLINE(bugprone-use-after-move)
        REQUIRE_FALSE(child.valid());
        {
            // Destroying the moved-from Task before awaiting must not destroy the frame.
            // NOLINTNEXTLINE(bugprone-use-after-move)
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

    // Timeout via within() cancels inner sleep and fails with ErrorKind::TimedOut.
    ErrorKind err_kind = ErrorKind::InvalidArgument;
    scope.spawn(
        [](FakeScheduler& s, std::stop_token st) -> Task<void> {
            co_await within(s, 25ms, st, [&s](std::stop_token child_stop) {
                return sleep_for(s, 500ms, std::move(child_stop));
            });
        }(sched, scope.stop_token()),
        [&](const Error& err) { err_kind = err.kind(); });

    sched.advance(25ms);
    REQUIRE(err_kind == ErrorKind::TimedOut);
    REQUIRE(scope.active_count() == 0);
    REQUIRE(sched.pending_timers() == 0);

    // A child that ignores its stop token and finishes after the deadline still times out.
    std::optional<ErrorKind> late_kind;
    bool late_returned = false;
    scope.spawn([](FakeScheduler& s, std::stop_token st, std::optional<ErrorKind>& kind,
                   bool& returned) -> Task<void> {
        try {
            (void)co_await within(s, 25ms, st,
                                  [&s](const std::stop_token&) { return ignores_stop(s); });
            returned = true;
        } catch (const Error& err) {
            kind = err.kind();
        }
    }(sched, scope.stop_token(), late_kind, late_returned));
    sched.advance(60ms);
    REQUIRE(late_kind == ErrorKind::TimedOut);
    REQUIRE_FALSE(late_returned);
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

TEST_CASE("ReadyGate wakes on ready, prunes waiters, and handles reset safely",
          "[core][primitives]") {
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
                if (err.kind() == ErrorKind::TimedOut) {
                    ++timeouts;
                }
            });
    }
    REQUIRE(slow_gate.waiter_count() == 5);
    sched.advance(40ms);
    REQUIRE(timeouts == 5);
    REQUIRE(slow_gate.waiter_count() == 0);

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

TEST_CASE("backoff_delay doubles up to its cap", "[core][primitives]") {
    static_assert(backoff_delay(0, 100ms, 500ms) == 100ms);
    static_assert(backoff_delay(1, 100ms, 500ms) == 200ms);
    static_assert(backoff_delay(2, 100ms, 500ms) == 400ms);
    static_assert(backoff_delay(3, 100ms, 500ms) == 500ms);
    static_assert(backoff_delay(1000, 100ms, 500ms) == 500ms);
    // A cap below the first delay never shortens it.
    static_assert(backoff_delay(2, 300ms, 100ms) == 300ms);
    REQUIRE(backoff_delay(4, 1s, 30s) == 16s);
}

TEST_CASE("ThreadPool runs work off-thread, propagates errors, and handles cancel-after-destroy",
          "[core][thread_pool]") {
    FakeScheduler sched;
    ThreadPool pool(2);
    REQUIRE(pool.worker_count() == 2);

    // 1. Return value and exception propagation.
    {
        TaskScope scope;
        int answer = 0;
        const auto main_tid = std::this_thread::get_id();
        std::thread::id worker_tid{};

        scope.spawn([](ThreadPool& p, FakeScheduler& s, std::stop_token st, int& out,
                       std::thread::id& tid) -> Task<void> {
            out = co_await p.run(s, st, [&tid]() {
                tid = std::this_thread::get_id();
                return 21 * 2;
            });
        }(pool, sched, scope.stop_token(), answer, worker_tid));

        REQUIRE(sched.wait_and_drain(1000ms));
        REQUIRE(answer == 42);
        REQUIRE(worker_tid != main_tid);
        REQUIRE(scope.active_count() == 0);

        std::string err_msg;
        scope.spawn(
            [](ThreadPool& p, FakeScheduler& s, std::stop_token st) -> Task<void> {
                co_await p.run(s, st, []() -> void { throw Error::failed("worker failed"); });
            }(pool, sched, scope.stop_token()),
            [&](const Error& err) { err_msg = err.what(); });

        REQUIRE(sched.wait_and_drain(1000ms));
        REQUIRE(err_msg == "worker failed");
    }

    // 2. Cancel-after-destroy while worker is mid-execution (verified under ASan/TSan).
    {
        std::latch started(1);
        std::latch release_worker(1);
        std::latch worker_done(1);
        bool resumed_after_destroy = false;

        {
            TaskScope scope;
            scope.spawn([](ThreadPool& p, FakeScheduler& s, std::stop_token st,
                           std::latch& on_start, std::latch& gate, std::latch& on_done,
                           bool& flag) -> Task<void> {
                (void)co_await p.run(s, st, [&on_start, &gate, &on_done]() {
                    on_start.count_down();
                    gate.wait();
                    on_done.count_down();
                    return 99;
                });
                flag = true;
            }(pool, sched, scope.stop_token(), started, release_worker, worker_done,
                                       resumed_after_destroy));

            started.wait();
            // Destroy TaskScope while the worker thread is still blocked in `gate.wait()`.
        }

        // Drain the stop_cb post, then release the worker and wait for its late completion post.
        sched.run_until_idle();
        release_worker.count_down();
        worker_done.wait();
        REQUIRE(sched.wait_and_drain(1000ms));
        REQUIRE_FALSE(resumed_after_destroy);
    }
}

TEST_CASE("ProcessExecutor interface works with FakeProcessExecutor", "[core][process]") {
    FakeScheduler sched;
    FakeProcessExecutor exec(sched);
    TaskScope scope;

    exec.on_run([](const ProcessSpec& spec) -> FakeProcessExecutor::RunPlan {
        if (!spec.argv.empty() && spec.argv[0] == "slow") {
            return {200ms, ProcessOutput{0, "late", ""}};
        }
        return {10ms, ProcessOutput{0, "hello\n", ""}};
    });

    ProcessOutput out;
    scope.spawn([](ProcessExecutor& proc, std::stop_token st, ProcessOutput& dst) -> Task<void> {
        dst = co_await proc.run(ProcessSpec{.argv = {"echo", "hello"}}, 100ms, st);
    }(exec, scope.stop_token(), out));

    sched.advance(10ms);
    REQUIRE(out.exit_code == 0);
    REQUIRE(out.stdout_text == "hello\n");
    REQUIRE(exec.recorded_specs().size() == 1);

    // Timeout propagates as ErrorKind::TimedOut.
    ErrorKind err_kind = ErrorKind::InvalidArgument;
    scope.spawn(
        [](ProcessExecutor& proc, std::stop_token st) -> Task<void> {
            (void)co_await proc.run(ProcessSpec{.argv = {"slow"}}, 50ms, st);
        }(exec, scope.stop_token()),
        [&](const Error& err) { err_kind = err.kind(); });

    sched.advance(50ms);
    REQUIRE(err_kind == ErrorKind::TimedOut);

    // Streaming spawn delivers callbacks and supports terminate/kill.
    struct FakeStream final : ProcessStream {
        bool terminated = false;
        bool killed = false;
        void terminate() override { terminated = true; }
        void kill() override { killed = true; }
        void write(std::string_view /*text*/) override {}
    };

    std::string line;
    int exit_code = -1;
    exec.on_spawn([](const ProcessSpec&, ProcessCallbacks cbs) -> std::unique_ptr<ProcessStream> {
        if (cbs.on_stdout) {
            cbs.on_stdout("tick\n");
        }
        if (cbs.on_exit) {
            cbs.on_exit(0, std::nullopt);
        }
        return std::make_unique<FakeStream>();
    });

    auto stream = exec.spawn(
        ProcessSpec{.argv = {"watch"}},
        ProcessCallbacks{
            .on_stdout = [&](std::string_view s) { line = std::string(s); },
            .on_stderr = {},
            .on_exit = [&](int code, const std::optional<std::string>&) { exit_code = code; },
        });
    REQUIRE(line == "tick\n");
    REQUIRE(exit_code == 0);
    stream->terminate();
    stream->kill();
}

TEST_CASE("Logging facade filters levels and routes messages to installed sink", "[core][log]") {
    struct Record {
        LogLevel level = LogLevel::Info;
        std::string target;
        std::string message;
    };
    static std::vector<Record>* g_records = nullptr;
    std::vector<Record> records;
    g_records = &records;

    const LogLevel prev_level = set_log_level(LogLevel::Warn);
    const LogSink prev_sink = set_log_sink([](LogLevel level, std::string_view target,
                                              std::string_view message) noexcept {
        if (g_records != nullptr) {
            g_records->push_back(Record{
                .level = level, .target = std::string(target), .message = std::string(message)});
        }
    });

    log_debug("network", "ignored {}", 1);
    log_info("network", "ignored {}", 2);
    log_warn("network", "link down: {}", "wlan0");
    log_error("audio", "pulse closed");

    set_log_sink(prev_sink);
    set_log_level(prev_level);
    g_records = nullptr;

    REQUIRE(records.size() == 2);
    REQUIRE(records[0].level == LogLevel::Warn);
    REQUIRE(records[0].target == "network");
    REQUIRE(records[0].message == "link down: wlan0");
    REQUIRE(records[1].level == LogLevel::Error);
    REQUIRE(records[1].target == "audio");
    REQUIRE(records[1].message == "pulse closed");
}

TEST_CASE("TaskScope::spawn enforces coroutine capture safety and supports deducing-this",
          "[core][task]") {
    // Standard capturing and by-reference deducing-this coroutine lambdas are rejected.
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-capturing-lambda-coroutines)
    static_assert(!detail::is_safe_coro_factory<decltype([x = 5](std::stop_token) -> Task<void> {
        (void)x;
        co_return;
    })>());
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-capturing-lambda-coroutines)
    static_assert(!detail::is_safe_coro_factory<decltype([x = 5](this auto&& self,
                                                                 std::stop_token) -> Task<void> {
        (void)self;
        (void)x;
        co_return;
    })>());

    // Captureless lambdas and C++23 by-value deducing-this lambdas are accepted.
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-capturing-lambda-coroutines)
    static_assert(detail::is_safe_coro_factory<decltype([x = 5](this auto self,
                                                                std::stop_token) -> Task<void> {
        (void)self;
        (void)x;
        co_return;
    })>());

    FakeScheduler sched;
    TaskScope scope;
    int result_bound = 0;
    int result_self = 0;

    // Variadic frame-bound arguments with automatic stop_token injection.
    scope.spawn(
        [](std::stop_token st, FakeScheduler& s, int multiplier, int& out) -> Task<void> {
            co_await sleep_for(s, 10ms, std::move(st));
            out = 7 * multiplier;
        },
        std::ref(sched), 6, std::ref(result_bound));

    // C++23 deducing-this closure copied into the coroutine frame.
    scope.spawn(
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-capturing-lambda-coroutines)
        [base = 100, &sched, &result_self](this auto self, std::stop_token st) -> Task<void> {
            co_await sleep_for(sched, 10ms, std::move(st));
            result_self = base + 23;
            (void)self;
        });

    sched.advance(10ms);
    REQUIRE(result_bound == 42);
    REQUIRE(result_self == 123);
    REQUIRE(scope.active_count() == 0);
}

namespace {

Task<std::string> connect_session(FakeScheduler& sched, int& calls, bool should_fail,
                                  std::stop_token stop) {
    ++calls;
    co_await sleep_for(sched, 30ms, std::move(stop));
    if (should_fail) {
        throw Error::failed("connect refused");
    }
    co_return "session-" + std::to_string(calls);
}

Task<void> once_get(AsyncOnce<std::string>& once, FakeScheduler& sched, std::stop_token stop,
                    int& calls, bool should_fail, std::chrono::milliseconds timeout,
                    std::string** out, std::optional<ErrorKind>* failure = nullptr) {
    try {
        std::string& value = co_await once.get(
            sched, timeout, std::move(stop), [&sched, &calls, should_fail](std::stop_token child) {
                return connect_session(sched, calls, should_fail, std::move(child));
            });
        if (out != nullptr) {
            *out = &value;
        }
    } catch (const Error& err) {
        if (failure == nullptr) {
            throw;
        }
        *failure = err.kind();
    }
}

} // namespace

TEST_CASE("AsyncOnce deduplicates concurrent init, retries after failure, and wakes on cancel",
          "[core][primitives]") {
    FakeScheduler sched;
    TaskScope scope;
    AsyncOnce<std::string> conn;
    int init_calls = 0;

    // 1. Two concurrent callers share one single-flight init and receive the same T&.
    std::string* ptr1 = nullptr;
    std::string* ptr2 = nullptr;
    scope.spawn(once_get(conn, sched, scope.stop_token(), init_calls, false, 100ms, &ptr1));
    scope.spawn(once_get(conn, sched, scope.stop_token(), init_calls, false, 100ms, &ptr2));

    REQUIRE(conn.is_in_flight());
    REQUIRE(init_calls == 1);
    sched.advance(30ms);
    REQUIRE(conn.is_ready());
    REQUIRE(ptr1 != nullptr);
    REQUIRE(ptr1 == ptr2);
    REQUIRE(*ptr1 == "session-1");
    REQUIRE(conn.try_get() == ptr1);

    // 2. Failure wakes waiters and allows the next caller to retry.
    conn.reset();
    REQUIRE_FALSE(conn.is_ready());

    int failures = 0;
    for (int i = 0; i < 2; ++i) {
        scope.spawn(once_get(conn, sched, scope.stop_token(), init_calls, true, 100ms, nullptr),
                    [&](const Error& err) {
                        if (err.kind() == ErrorKind::Failed) {
                            ++failures;
                        }
                    });
    }
    sched.advance(30ms);
    REQUIRE(failures == 2);
    REQUIRE_FALSE(conn.is_ready());
    REQUIRE_FALSE(conn.is_in_flight());

    // Subsequent call retries cleanly.
    std::string* retried = nullptr;
    scope.spawn(once_get(conn, sched, scope.stop_token(), init_calls, false, 100ms, &retried));
    sched.advance(30ms);
    REQUIRE(retried != nullptr);
    REQUIRE(*retried == "session-3");

    // 3. Destroying the first caller's TaskScope wakes a waiting second caller with Cancelled.
    conn.reset();
    std::optional<ErrorKind> second_failure;
    {
        TaskScope first_scope;
        first_scope.spawn(
            once_get(conn, sched, first_scope.stop_token(), init_calls, false, 100ms, nullptr));
        scope.spawn(once_get(conn, sched, scope.stop_token(), init_calls, false, 500ms, nullptr,
                             &second_failure));

        REQUIRE(conn.is_in_flight());
        // Destroy first_scope while init is in flight!
    }
    sched.run_until_idle();
    REQUIRE(second_failure == ErrorKind::Cancelled);
    REQUIRE_FALSE(conn.is_in_flight());
}

namespace {

struct CallbackProbe {
    std::optional<Completion<int>> completion;
    int cancels = 0;
    std::optional<int> value;
    std::optional<ErrorKind> failure;
};

Task<void> await_probe(FakeScheduler& sched, std::stop_token stop, CallbackProbe& probe) {
    try {
        probe.value = co_await await_callback<int>(sched, std::move(stop),
                                                   [&probe](const Completion<int>& done) {
                                                       probe.completion = done;
                                                       return [&probe]() { ++probe.cancels; };
                                                   });
    } catch (const Error& err) {
        probe.failure = err.kind();
    }
}

} // namespace

TEST_CASE("await_callback resumes with the value, error, or Cancelled", "[core][async_op]") {
    FakeScheduler sched;

    SECTION("a value, from another thread") {
        TaskScope scope;
        CallbackProbe probe;
        scope.spawn(await_probe(sched, scope.stop_token(), probe));
        REQUIRE(probe.completion);
        REQUIRE_FALSE(probe.value);

        std::thread([done = *probe.completion] { done.set_value(7); }).join();
        REQUIRE(sched.wait_and_drain(1s));
        REQUIRE(probe.value == 7);
        REQUIRE(probe.cancels == 0); // a finished operation is never cancelled
        REQUIRE(scope.active_count() == 0);
    }

    SECTION("an error") {
        TaskScope scope;
        CallbackProbe probe;
        scope.spawn(await_probe(sched, scope.stop_token(), probe));
        probe.completion->set_error(Error::failed("refused"));
        sched.run_until_idle();
        REQUIRE(probe.failure == ErrorKind::Failed);
        REQUIRE(probe.cancels == 0);
    }

    SECTION("stop cancels the operation and drops a late completion") {
        TaskScope scope;
        CallbackProbe probe;
        scope.spawn(await_probe(sched, scope.stop_token(), probe));
        scope.request_stop();
        sched.run_until_idle();
        REQUIRE(probe.failure == ErrorKind::Cancelled);
        REQUIRE(probe.cancels == 1);

        probe.completion->set_value(9); // arrives late
        sched.run_until_idle();
        REQUIRE_FALSE(probe.value);
    }

    SECTION("already stopped never starts the operation") {
        TaskScope scope;
        scope.request_stop();
        CallbackProbe probe;
        scope.spawn(await_probe(sched, scope.stop_token(), probe));
        REQUIRE_FALSE(probe.completion);
        REQUIRE(probe.failure == ErrorKind::Cancelled);
    }

    SECTION("destroying the coroutine cancels the operation and drops a late completion") {
        CallbackProbe probe;
        {
            TaskScope scope;
            scope.spawn(await_probe(sched, scope.stop_token(), probe));
            REQUIRE(probe.completion);
        }
        REQUIRE(probe.cancels == 1);
        probe.completion->set_value(5);
        sched.run_until_idle();
        REQUIRE_FALSE(probe.value);
        REQUIRE_FALSE(probe.failure);
    }
}

TEST_CASE("a repeating timer calls every period until stopped", "[core][timer]") {
    lunebar::testing::FakeScheduler scheduler;
    lunebar::core::RepeatingTimer timer;
    int calls = 0;
    timer.start(scheduler, std::chrono::seconds(1), [&] { ++calls; });
    CHECK(timer.active());
    scheduler.advance(std::chrono::milliseconds(900));
    CHECK(calls == 0);
    scheduler.advance(std::chrono::milliseconds(100));
    CHECK(calls == 1);
    scheduler.advance(std::chrono::seconds(2));
    CHECK(calls == 3);
    timer.stop();
    CHECK_FALSE(timer.active());
    scheduler.advance(std::chrono::seconds(5));
    CHECK(calls == 3);
}

TEST_CASE("a repeating timer may be stopped by its own call and replaced", "[core][timer]") {
    lunebar::testing::FakeScheduler scheduler;
    lunebar::core::RepeatingTimer timer;
    int calls = 0;
    timer.start(scheduler, std::chrono::seconds(1), [&] {
        ++calls;
        timer.stop();
    });
    scheduler.advance(std::chrono::seconds(3));
    CHECK(calls == 1);
    timer.start(scheduler, std::chrono::seconds(1), [&] { calls += 10; });
    scheduler.advance(std::chrono::seconds(1));
    CHECK(calls == 11);
}
