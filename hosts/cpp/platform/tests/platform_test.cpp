#include "lunebar/core/log.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/gio_call.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/platform/log_sink.hpp"

#include <giomm/init.h>
#include <giomm/subprocess.h>
#include <glib.h>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace lunebar;
using core::Error;
using core::ErrorKind;
using core::Task;
using core::TaskScope;
using platform::GlibScheduler;

namespace {

/// A private main context made the thread default, so GIO callbacks land on it.
class TestContext {
public:
    TestContext() : context_((Gio::init(), Glib::MainContext::create())) {
        context_->push_thread_default();
    }
    ~TestContext() { context_->pop_thread_default(); }

    TestContext(const TestContext&) = delete;
    TestContext& operator=(const TestContext&) = delete;

    [[nodiscard]] const Glib::RefPtr<Glib::MainContext>& get() const { return context_; }

    /// Iterates the context until `done()` or `limit` passes. Returns whether `done()` held.
    bool pump(const std::function<bool()>& done, std::chrono::milliseconds limit = 2s) const {
        const auto deadline = std::chrono::steady_clock::now() + limit;
        while (!done()) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            context_->iteration(false);
            std::this_thread::sleep_for(1ms);
        }
        return true;
    }

    /// Kills `proc`, iterates until it is reaped, and releases it, so GLib finalizes the object
    /// before the test ends (a live child would otherwise show up as a leak).
    void reap(Glib::RefPtr<Gio::Subprocess>& proc) const {
        proc->force_exit();
        (void)pump([&proc] { return proc->get_identifier().empty(); });
        proc.reset();
        pump_for(10ms);
    }

    /// Iterates for `span` regardless, to let any late callback fire.
    void pump_for(std::chrono::milliseconds span) const {
        (void)pump([] { return false; }, span);
    }

private:
    Glib::RefPtr<Glib::MainContext> context_;
};

/// Lines `core::log` sent to GLib, captured by the process-wide writer (set once, before any log).
std::vector<std::pair<std::string, std::string>>& captured_logs() {
    static std::vector<std::pair<std::string, std::string>> lines;
    return lines;
}

GLogWriterOutput capture_writer([[maybe_unused]] GLogLevelFlags level, const GLogField* fields,
                                gsize count, [[maybe_unused]] gpointer user_data) {
    std::string domain;
    std::string message;
    for (gsize i = 0; i < count; ++i) {
        const std::string key = fields[i].key;
        const std::string value(
            static_cast<const char*>(fields[i].value),
            fields[i].length < 0
                ? std::char_traits<char>::length(static_cast<const char*>(fields[i].value))
                : static_cast<std::size_t>(fields[i].length));
        if (key == "GLIB_DOMAIN") {
            domain = value;
        } else if (key == "MESSAGE") {
            message = value;
        }
    }
    captured_logs().emplace_back(domain, message);
    return G_LOG_WRITER_HANDLED;
}

/// GLib allows one writer per process, set before the first log: only the log test needs it.
void install_capture_writer() {
    static const bool installed = [] {
        g_log_set_writer_func(&capture_writer, nullptr, nullptr);
        return true;
    }();
    (void)installed;
}

/// A GIO call that waits for `proc` to exit.
auto wait_for(const Glib::RefPtr<Gio::Subprocess>& proc, GlibScheduler& sched,
              std::chrono::milliseconds timeout, std::stop_token stop) {
    return platform::gio_call(
        sched, timeout, std::move(stop),
        [proc](const Gio::SlotAsyncReady& slot, const Glib::RefPtr<Gio::Cancellable>& cancellable) {
            proc->wait_async(slot, cancellable);
        },
        [proc](const Glib::RefPtr<Gio::AsyncResult>& result) { proc->wait_finish(result); });
}

/// Runs `wait_for` and records the outcome: the exit status's success, or the error kind.
Task<void> wait_and_record(Glib::RefPtr<Gio::Subprocess> proc, GlibScheduler& sched,
                           std::chrono::milliseconds timeout, std::stop_token stop,
                           std::optional<bool>& finished, std::optional<ErrorKind>& failure) {
    try {
        co_await wait_for(proc, sched, timeout, std::move(stop));
        finished = true;
    } catch (const Error& err) {
        failure = err.kind();
    }
}

Glib::RefPtr<Gio::Subprocess> sleeper(std::string seconds) {
    return Gio::Subprocess::create({"sleep", std::move(seconds)});
}

} // namespace

TEST_CASE("GlibScheduler runs posts before idles, fires timers, and cancels them",
          "[platform][scheduler]") {
    TestContext loop;
    GlibScheduler sched(loop.get());

    std::vector<std::string> order;
    sched.idle([&order] { order.emplace_back("idle"); });
    sched.post([&order] { order.emplace_back("post"); });
    REQUIRE(loop.pump([&order] { return order.size() == 2; }));
    REQUIRE(order == std::vector<std::string>{"post", "idle"});

    bool fired = false;
    bool cancelled_fired = false;
    (void)sched.after(10ms, [&fired] { fired = true; });
    const auto cancelled = sched.after(10ms, [&cancelled_fired] { cancelled_fired = true; });
    sched.cancel_timer(cancelled);
    sched.cancel_timer(cancelled); // cancelling twice is harmless
    REQUIRE(loop.pump([&fired] { return fired; }));
    loop.pump_for(30ms);
    REQUIRE_FALSE(cancelled_fired);
}

TEST_CASE("GlibScheduler::post is thread-safe and a failing job does not escape",
          "[platform][scheduler]") {
    TestContext loop;
    GlibScheduler sched(loop.get());

    std::atomic<int> ran{0};
    std::thread worker([&sched, &ran] {
        for (int i = 0; i < 50; ++i) {
            sched.post([&ran] { ++ran; });
        }
    });
    worker.join();
    sched.post([] { throw Error::failed("job failed"); });
    sched.post([&ran] { ++ran; });
    REQUIRE(loop.pump([&ran] { return ran == 51; }));
}

TEST_CASE("destroying GlibScheduler cancels its timers", "[platform][scheduler]") {
    TestContext loop;
    bool fired = false;
    {
        GlibScheduler sched(loop.get());
        (void)sched.after(10ms, [&fired] { fired = true; });
    }
    loop.pump_for(40ms);
    REQUIRE_FALSE(fired);
}

TEST_CASE("core coroutines run on GlibScheduler", "[platform][scheduler]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;

    bool slept = false;
    scope.spawn([](GlibScheduler& s, std::stop_token st, bool& out) -> Task<void> {
        co_await core::sleep_for(s, 15ms, std::move(st));
        out = true;
    }(sched, scope.stop_token(), slept));
    REQUIRE(loop.pump([&slept] { return slept; }));

    std::optional<ErrorKind> failure;
    scope.spawn(
        [](GlibScheduler& s, std::stop_token st, std::optional<ErrorKind>& out) -> Task<void> {
            try {
                co_await core::within(s, 15ms, std::move(st), [&s](const std::stop_token& child) {
                    return core::sleep_for(s, 5s, child);
                });
            } catch (const Error& err) {
                out = err.kind();
            }
        }(sched, scope.stop_token(), failure));
    REQUIRE(loop.pump([&failure] { return failure.has_value(); }));
    REQUIRE(failure == ErrorKind::TimedOut);
    REQUIRE(scope.active_count() == 0);
}

TEST_CASE("gio_call returns the finished result", "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;

    std::optional<bool> finished;
    std::optional<ErrorKind> failure;
    auto proc = Gio::Subprocess::create({"true"});
    scope.spawn(wait_and_record(proc, sched, 2s, scope.stop_token(), finished, failure));
    REQUIRE(loop.pump([&] { return finished || failure; }));
    REQUIRE_FALSE(failure);
    REQUIRE(finished == true);
    loop.reap(proc);
}

TEST_CASE("gio_call cancels the GIO call when stopped", "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;

    std::optional<bool> finished;
    std::optional<ErrorKind> failure;
    auto proc = sleeper("5");
    scope.spawn(wait_and_record(proc, sched, 2s, scope.stop_token(), finished, failure));
    REQUIRE_FALSE(finished);

    scope.request_stop();
    REQUIRE(loop.pump([&] { return failure.has_value(); }));
    REQUIRE(failure == ErrorKind::Cancelled);
    loop.reap(proc);
}

TEST_CASE("gio_call times out and cancels the GIO call", "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;

    std::optional<bool> finished;
    std::optional<ErrorKind> failure;
    auto proc = sleeper("5");
    scope.spawn(wait_and_record(proc, sched, 30ms, scope.stop_token(), finished, failure));
    REQUIRE(loop.pump([&] { return failure.has_value(); }));
    REQUIRE(failure == ErrorKind::TimedOut);
    REQUIRE_FALSE(finished);
    loop.reap(proc);
}

TEST_CASE("gio_call ignores a late callback after the coroutine is destroyed",
          "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    auto proc = sleeper("5");

    std::optional<bool> finished;
    std::optional<ErrorKind> failure;
    {
        TaskScope scope;
        scope.spawn(wait_and_record(proc, sched, 2s, scope.stop_token(), finished, failure));
        // Destroying the scope destroys the suspended coroutine while the GIO call is in flight.
    }
    proc->force_exit();
    loop.pump_for(100ms); // the cancelled/exit callbacks arrive now; they must be ignored
    REQUIRE_FALSE(finished);
    REQUIRE_FALSE(failure);
    loop.reap(proc);
}

TEST_CASE("gio_call fails fast when already stopped", "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;
    scope.request_stop();

    std::optional<bool> finished;
    std::optional<ErrorKind> failure;
    auto proc = sleeper("5");
    scope.spawn(wait_and_record(proc, sched, 2s, scope.stop_token(), finished, failure));
    loop.pump_for(10ms);
    REQUIRE_FALSE(finished);
    loop.reap(proc);
}

TEST_CASE("GLib log sink forwards core logs with the target as domain", "[platform][log]") {
    install_capture_writer();
    platform::install_glib_log_sink();
    captured_logs().clear();

    core::log_warn("network", "link {} is down", "wlan0");
    REQUIRE(captured_logs().size() == 1);
    REQUIRE(captured_logs()[0].first == "network");
    REQUIRE(captured_logs()[0].second == "link wlan0 is down");

    core::set_log_sink(nullptr);
}
