#pragma once

#include "lunebar/core/async_op.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <giomm/asyncresult.h>
#include <giomm/cancellable.h>
#include <glibmm/error.h>
#include <glibmm/refptr.h>

#include <chrono>
#include <stop_token>
#include <type_traits>
#include <utility>

namespace lunebar::platform {

/// A GLib/GIO error as a `core::Error`: `G_IO_ERROR_CANCELLED` is `Cancelled`,
/// `G_IO_ERROR_TIMED_OUT` is `TimedOut`, anything else is `Failed`.
[[nodiscard]] core::Error error_from_glib(const Glib::Error& err);

/// What a `finish` callable returns: the value of the GIO call.
template <typename Finish>
using GioResult = std::invoke_result_t<Finish&, const Glib::RefPtr<Gio::AsyncResult>&>;

namespace detail {

/// Ends the GIO call and hands the outcome over: only called while the operation is still wanted.
template <typename Finish>
void finish_gio_call(const core::Completion<GioResult<Finish>>& done, Finish& finish,
                     const Glib::RefPtr<Gio::AsyncResult>& async_result) {
    try {
        if constexpr (std::is_void_v<GioResult<Finish>>) {
            finish(async_result);
            done.set_done();
        } else {
            done.set_value(finish(async_result));
        }
    } catch (const Glib::Error& err) {
        done.set_error(error_from_glib(err));
    } catch (...) {
        done.set_error(core::current_exception_as_error());
    }
}

} // namespace detail

/// Runs one GIO `_async` / `_finish` pair as a coroutine.
///
/// `start(slot, cancellable)` begins the call (for example `proc->wait_async(slot, cancellable)`),
/// and `finish(async_result)` ends it (`proc->wait_finish(async_result)`). The wait always has a
/// `timeout` and ends early on `stop`: both cancel the GIO call through its `Gio::Cancellable`.
/// Errors surface as `core::Error` (`Cancelled`, `TimedOut`, `Failed`), never `Glib::Error`,
/// including one `start` throws at once.
///
/// `finish` runs only while the call is still wanted: a GIO callback that arrives after the call
/// was stopped, timed out, or its coroutine destroyed is dropped without calling `finish` (GIO
/// frees the unclaimed result), so `finish` may use what the caller owns. `start` and `finish` are
/// copied, though, and outlive the call until GIO calls back: capture by value, not by reference.
/// `Gio::init()` must have run (a `Gtk::Application` does it): without it giomm never frees its
/// wrapper objects.
template <typename Start, typename Finish>
[[nodiscard]] core::Task<GioResult<Finish>>
gio_call(core::Scheduler& scheduler, std::chrono::milliseconds timeout, std::stop_token stop,
         Start start, Finish finish) {
    using Result = GioResult<Finish>;
    co_return co_await core::within(
        scheduler, timeout, std::move(stop),
        [&scheduler, start = std::move(start),
         finish = std::move(finish)](const std::stop_token& child) {
            return core::await_callback<Result>(
                scheduler, child, [start, finish](const core::Completion<Result>& done) {
                    auto cancellable = Gio::Cancellable::create();
                    try {
                        start(Gio::SlotAsyncReady(
                                  [done, finish](Glib::RefPtr<Gio::AsyncResult>& async_result) {
                                      if (!done.active()) {
                                          return; // stopped, timed out or gone: nobody wants it
                                      }
                                      auto finisher = finish;
                                      detail::finish_gio_call(done, finisher, async_result);
                                  }),
                              cancellable);
                    } catch (const Glib::Error& err) {
                        throw error_from_glib(err);
                    }
                    return [cancellable]() { cancellable->cancel(); };
                });
        });
}

} // namespace lunebar::platform
