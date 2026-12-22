#include "lunebar/core/task.hpp"
#include "lunebar/platform/gio_await.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/platform/logging.hpp"

#include <giomm/init.h>
#include <glib.h>
#include <glibmm/main.h>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace lunebar::core;
using namespace lunebar::platform;

namespace {

void pump_context(const Glib::RefPtr<Glib::MainContext>& ctx, int max_iterations = 64) {
    for (int i = 0; i < max_iterations && ctx->pending(); ++i) {
        ctx->iteration(false);
    }
}

void run_until(const Glib::RefPtr<Glib::MainContext>& ctx, const std::function<bool()>& pred,
               std::chrono::milliseconds limit = 500ms) {
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (!pred() && std::chrono::steady_clock::now() < deadline) {
        ctx->iteration(false);
    }
}

} // namespace

TEST_CASE("GlibScheduler posts, fires timers, and ignores callbacks after destruction",
          "[platform][scheduler]") {
    Gio::init();
    auto ctx = Glib::MainContext::create();
    bool fired_after_destroy = false;

    {
        GlibScheduler sched(ctx);
        bool posted = false;
        bool timed = false;
        bool cancelled_fired = false;

        sched.post([&]() { posted = true; });
        const TimerId c = sched.after(5ms, [&]() { cancelled_fired = true; });
        sched.cancel_timer(c);
        (void)sched.after(5ms, [&]() { timed = true; });

        run_until(ctx, [&]() { return posted && timed; });
        REQUIRE(posted);
        REQUIRE(timed);
        REQUIRE_FALSE(cancelled_fired);

        // Schedule a post right before destroying the scheduler.
        sched.post([&]() { fired_after_destroy = true; });
    }

    pump_context(ctx);
    REQUIRE_FALSE(fired_after_destroy);
}

TEST_CASE("gio_call completes, times out, and cancels cleanly", "[platform][gio]") {
    Gio::init();
    auto ctx = Glib::MainContext::create();
    GlibScheduler sched(ctx);
    TaskScope scope;

    // 1. Normal completion.
    int result = 0;
    scope.spawn([](GlibScheduler& s, std::stop_token st, int& out) -> Task<void> {
        out = co_await gio_call(
            s, 200ms, st,
            [&s](Gio::SlotAsyncReady slot, const Glib::RefPtr<Gio::Cancellable>& /*cancellable*/) {
                s.post([slot = std::move(slot)]() mutable {
                    Glib::RefPtr<Gio::AsyncResult> empty;
                    slot(empty);
                });
            },
            [](Glib::RefPtr<Gio::AsyncResult>& /*res*/) -> int { return 77; });
    }(sched, scope.stop_token(), result));

    run_until(ctx, [&]() { return result == 77; });
    REQUIRE(result == 77);
    REQUIRE(scope.active_count() == 0);

    // 2. Timeout triggers Gio::Cancellable and fails with "Timed out".
    bool cancellable_fired = false;
    ErrorKind timeout_kind = ErrorKind::Invalid;
    std::string timeout_reason;
    scope.spawn(
        [](GlibScheduler& s, std::stop_token st, bool& canc_flag) -> Task<void> {
            co_await gio_call(
                s, 15ms, st,
                [&s, &canc_flag](Gio::SlotAsyncReady slot,
                                 const Glib::RefPtr<Gio::Cancellable>& cancellable) {
                    auto holder = std::make_shared<Gio::SlotAsyncReady>(std::move(slot));
                    cancellable->connect([&s, &canc_flag, holder]() {
                        canc_flag = true;
                        s.post([holder]() {
                            Glib::RefPtr<Gio::AsyncResult> empty;
                            (*holder)(empty);
                        });
                    });
                },
                [](Glib::RefPtr<Gio::AsyncResult>& /*res*/) {});
        }(sched, scope.stop_token(), cancellable_fired),
        [&](const Error& err) {
            timeout_kind = err.kind();
            timeout_reason = err.reason();
        });

    run_until(ctx, [&]() { return timeout_kind == ErrorKind::Failed; });
    REQUIRE(cancellable_fired);
    REQUIRE(timeout_kind == ErrorKind::Failed);
    REQUIRE(timeout_reason == "Timed out");
    REQUIRE(scope.active_count() == 0);
}

TEST_CASE("gio_call handles cancel-after-destroy with late GIO callback safely",
          "[platform][gio][cancel-after-destroy]") {
    Gio::init();
    auto ctx = Glib::MainContext::create();
    GlibScheduler sched(ctx);

    Gio::SlotAsyncReady saved_late_slot;
    Glib::RefPtr<Gio::Cancellable> saved_cancellable;
    bool resumed_after_destroy = false;

    {
        TaskScope scope;
        scope.spawn([](GlibScheduler& s, std::stop_token st, Gio::SlotAsyncReady& out_slot,
                       Glib::RefPtr<Gio::Cancellable>& out_cancellable, bool& flag) -> Task<void> {
            co_await gio_call(
                s, 5000ms, st,
                [&out_slot, &out_cancellable](Gio::SlotAsyncReady slot,
                                              Glib::RefPtr<Gio::Cancellable> cancellable) {
                    out_slot = std::move(slot);
                    out_cancellable = std::move(cancellable);
                },
                [](Glib::RefPtr<Gio::AsyncResult>& /*res*/) {});
            flag = true;
        }(sched, scope.stop_token(), saved_late_slot, saved_cancellable, resumed_after_destroy));

        REQUIRE(static_cast<bool>(saved_cancellable));
        REQUIRE_FALSE(saved_cancellable->is_cancelled());
        REQUIRE(scope.active_count() == 1);
        // Destroy TaskScope while the GIO operation is still in flight!
    }

    // Destroying the scope must have cancelled the Gio::Cancellable.
    REQUIRE(saved_cancellable->is_cancelled());

    // Now simulate a late GIO callback arriving AFTER the coroutine frame was destroyed.
    Glib::RefPtr<Gio::AsyncResult> empty;
    saved_late_slot(empty);
    pump_context(ctx);

    REQUIRE_FALSE(resumed_after_destroy);
}

TEST_CASE("gio_call supports cross-thread cancellation without racing on scheduler",
          "[platform][gio][threads]") {
    Gio::init();
    auto ctx = Glib::MainContext::create();
    GlibScheduler sched(ctx);
    TaskScope scope;
    std::stop_source stop_src;

    bool finished = false;
    bool got_cancelled = false;
    scope.spawn([](GlibScheduler& s, std::stop_token st, bool& done_flag,
                   bool& canc_flag) -> Task<void> {
        try {
            co_await gio_call(
                s, 5000ms, st,
                [&s](Gio::SlotAsyncReady slot, const Glib::RefPtr<Gio::Cancellable>& cancellable) {
                    auto holder = std::make_shared<Gio::SlotAsyncReady>(std::move(slot));
                    cancellable->connect([&s, holder]() {
                        s.post([holder]() {
                            Glib::RefPtr<Gio::AsyncResult> empty;
                            (*holder)(empty);
                        });
                    });
                },
                [](Glib::RefPtr<Gio::AsyncResult>& /*res*/) {});
        } catch (const Error& err) {
            canc_flag = (err.kind() == ErrorKind::Cancelled);
        }
        done_flag = true;
    }(sched, stop_src.get_token(), finished, got_cancelled));

    std::jthread canceller([&stop_src]() { stop_src.request_stop(); });
    canceller.join();

    run_until(ctx, [&]() { return finished; });
    REQUIRE(finished);
    REQUIRE(got_cancelled);
    REQUIRE(scope.active_count() == 0);
}

TEST_CASE("GlibLogSink routes per-service spdlog loggers through GLib", "[platform][logging]") {
    struct Capture {
        std::string domain;
        GLogLevelFlags level = G_LOG_LEVEL_MESSAGE;
        std::string message;
    };
    Capture cap;

    const auto all_levels = static_cast<unsigned int>(G_LOG_LEVEL_MASK) |
                            static_cast<unsigned int>(G_LOG_FLAG_FATAL) |
                            static_cast<unsigned int>(G_LOG_FLAG_RECURSION);
    const guint handler_id = g_log_set_handler(
        "lunebar.network", static_cast<GLogLevelFlags>(all_levels),
        [](const gchar* domain, GLogLevelFlags level, const gchar* msg, gpointer data) {
            auto* out = static_cast<Capture*>(data);
            out->domain = domain != nullptr ? domain : "";
            out->level = level;
            out->message = msg != nullptr ? msg : "";
        },
        &cap);

    init_logging(true);
    logger("network")->warn("link down: {}", "wlan0");
    g_log_remove_handler("lunebar.network", handler_id);

    REQUIRE(cap.domain == "lunebar.network");
    REQUIRE((static_cast<unsigned int>(cap.level) &
             static_cast<unsigned int>(G_LOG_LEVEL_WARNING)) != 0);
    REQUIRE(cap.message == "link down: wlan0");
}
