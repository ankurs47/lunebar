#pragma once

#include "lunebar/core/error.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <giomm/asyncresult.h>
#include <giomm/cancellable.h>
#include <giomm/error.h>
#include <glibmm/error.h>
#include <glibmm/refptr.h>

#include <atomic>
#include <chrono>
#include <coroutine>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <type_traits>
#include <utility>

namespace lunebar::platform {

namespace detail {

struct GioOpState {
    Glib::RefPtr<Gio::Cancellable> cancellable = Gio::Cancellable::create();
    Glib::RefPtr<Gio::AsyncResult> result;
    core::Scheduler* scheduler = nullptr;
    core::TimerId timer_id = 0;
    std::coroutine_handle<> continuation;
    bool done = false;
    bool destroyed = false;
    std::atomic<bool> timed_out{false};
    std::atomic<bool> cancelled{false};
};

template <typename StartFn, typename FinishFn> struct GioAwaiter {
    using Result = std::invoke_result_t<FinishFn, Glib::RefPtr<Gio::AsyncResult>&>;

    core::Scheduler& scheduler;
    std::chrono::milliseconds timeout;
    std::stop_token stop;
    StartFn start;
    FinishFn finish;
    std::shared_ptr<GioOpState> state = std::make_shared<GioOpState>();
    std::optional<std::stop_callback<std::function<void()>>> stop_cb = std::nullopt;

    ~GioAwaiter() {
        state->destroyed = true;
        stop_cb.reset();
        if (state->timer_id != 0 && state->scheduler != nullptr) {
            state->scheduler->cancel_timer(state->timer_id);
            state->timer_id = 0;
        }
        if (!state->done && state->cancellable) {
            state->cancellable->cancel();
        }
    }

    [[nodiscard]] bool await_ready() const noexcept { return stop.stop_requested(); }

    void await_suspend(std::coroutine_handle<> h) {
        state->scheduler = &scheduler;
        state->continuation = h;

        auto st = state;
        // `Gio::Cancellable::cancel()` is thread-safe; avoid touching scheduler state from
        // whichever thread invokes `request_stop()`. The main-thread completion or destructor
        // cancels `timer_id`.
        stop_cb.emplace(stop, [st]() {
            st->cancelled.store(true, std::memory_order_release);
            if (st->cancellable) {
                st->cancellable->cancel();
            }
        });

        state->timer_id = scheduler.after(timeout, [st]() {
            if (st->done || st->destroyed) {
                return;
            }
            st->timer_id = 0;
            st->timed_out.store(true, std::memory_order_release);
            if (st->cancellable) {
                st->cancellable->cancel();
            }
        });

        Gio::SlotAsyncReady slot = [st](Glib::RefPtr<Gio::AsyncResult>& res) {
            core::c_boundary(
                [&]() {
                    if (st->destroyed || st->done) {
                        return;
                    }
                    st->done = true;
                    st->result = res;
                    if (st->timer_id != 0 && st->scheduler != nullptr) {
                        st->scheduler->cancel_timer(st->timer_id);
                        st->timer_id = 0;
                    }
                    st->continuation.resume();
                },
                [](const core::Error&) noexcept {});
        };

        auto cancellable = state->cancellable;
        start(std::move(slot), std::move(cancellable));
    }

    Result await_resume() {
        const bool was_timed_out = state->timed_out.load(std::memory_order_acquire);
        const bool was_cancelled = state->cancelled.load(std::memory_order_acquire);
        if (was_timed_out && !was_cancelled) {
            throw core::Error::failed("timed out", "Timed out");
        }
        if (was_cancelled || stop.stop_requested()) {
            throw core::Error::cancelled();
        }
        try {
            if constexpr (std::is_void_v<Result>) {
                finish(state->result);
                return;
            } else {
                return finish(state->result);
            }
        } catch (const Gio::Error& err) {
            if (err.code() == Gio::Error::CANCELLED) {
                if (was_timed_out) {
                    throw core::Error::failed("timed out", "Timed out");
                }
                throw core::Error::cancelled();
            }
            throw core::Error::failed(err.what());
        } catch (const Glib::Error& err) {
            throw core::Error::failed(err.what());
        }
    }
};

} // namespace detail

/// Generic C++20 coroutine awaiter for GIO `_async`/`_finish` pairs.
/// Enforces a mandatory timeout, links `std::stop_token` to `Gio::Cancellable`, and ignores late
/// callbacks arriving after the coroutine frame has been destroyed.
template <typename StartFn, typename FinishFn>
auto gio_call(core::Scheduler& scheduler, std::chrono::milliseconds timeout, std::stop_token stop,
              StartFn start, FinishFn finish)
    -> core::Task<std::invoke_result_t<FinishFn, Glib::RefPtr<Gio::AsyncResult>&>> {
    using Result = std::invoke_result_t<FinishFn, Glib::RefPtr<Gio::AsyncResult>&>;
    detail::GioAwaiter<StartFn, FinishFn> awaiter{
        scheduler, timeout, std::move(stop), std::move(start), std::move(finish),
    };
    if constexpr (std::is_void_v<Result>) {
        co_await awaiter;
    } else {
        co_return co_await awaiter;
    }
}

} // namespace lunebar::platform
