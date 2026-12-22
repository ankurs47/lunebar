#pragma once

#include "lunebar/core/error.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <concepts>
#include <coroutine>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <type_traits>
#include <utility>
#include <variant>

namespace lunebar::core {

template <typename T, typename Start> class CallbackAwaiter;

namespace detail {

struct Done {};

template <typename T> using Delivered = std::conditional_t<std::is_void_v<T>, Done, T>;

/// What the callback side and the awaiting coroutine share. Touched on the scheduler's thread only:
/// every completion and cancellation reaches it through `Scheduler::post`.
template <typename T> struct AsyncOpState {
    using Outcome = std::variant<Delivered<T>, Error>;

    std::coroutine_handle<> continuation;
    std::move_only_function<void()> cancel;
    std::optional<Outcome> outcome;
    bool destroyed = false;

    /// Resumes the coroutine with `result`, unless it already finished or was destroyed.
    void deliver(Outcome result) {
        if (destroyed || outcome.has_value()) {
            return;
        }
        outcome.emplace(std::move(result));
        continuation.resume();
    }

    /// Stops the operation and resumes the coroutine with `Cancelled`.
    void cancel_now() {
        if (destroyed || outcome.has_value()) {
            return;
        }
        outcome.emplace(Error::cancelled());
        if (cancel) {
            cancel();
        }
        continuation.resume();
    }
};

} // namespace detail

/// How a callback-driven operation finishes the coroutine awaiting it. Cheap to copy, callable
/// from any thread, and harmless after the coroutine is gone or has been cancelled (a late
/// completion is dropped). The `Scheduler` must outlive every completion.
template <typename T> class Completion {
public:
    template <typename U>
        requires(!std::is_void_v<T> && std::constructible_from<T, U>)
    void set_value(U&& value) const {
        finish(typename State::Outcome(std::in_place_index<0>, std::forward<U>(value)));
    }

    void set_done() const
        requires(std::is_void_v<T>)
    {
        finish(typename State::Outcome(std::in_place_index<0>));
    }

    void set_error(Error error) const {
        finish(typename State::Outcome(std::in_place_index<1>, std::move(error)));
    }

private:
    using State = detail::AsyncOpState<T>;
    template <typename U, typename Start> friend class CallbackAwaiter;

    Completion(std::shared_ptr<State> state, Scheduler& scheduler)
        : state_(std::move(state)), scheduler_(&scheduler) {}

    void finish(typename State::Outcome outcome) const {
        scheduler_->post([state = state_, result = std::move(outcome)]() mutable {
            state->deliver(std::move(result));
        });
    }

    std::shared_ptr<State> state_;
    Scheduler* scheduler_;
};

/// Suspends the coroutine until `start` 's operation completes, is stopped, or the coroutine is
/// destroyed. See `await_callback`.
template <typename T, typename Start> class CallbackAwaiter {
public:
    CallbackAwaiter(Scheduler& scheduler, std::stop_token stop, Start start)
        : scheduler_(scheduler), stop_(std::move(stop)), start_(std::move(start)),
          state_(std::make_shared<detail::AsyncOpState<T>>()) {}

    ~CallbackAwaiter() {
        state_->destroyed = true;
        stop_callback_.reset();
        if (!state_->outcome.has_value() && state_->cancel) {
            state_->cancel();
        }
    }

    CallbackAwaiter(const CallbackAwaiter&) = delete;
    CallbackAwaiter& operator=(const CallbackAwaiter&) = delete;
    CallbackAwaiter(CallbackAwaiter&&) = delete;
    CallbackAwaiter& operator=(CallbackAwaiter&&) = delete;

    [[nodiscard]] bool await_ready() const noexcept { return stop_.stop_requested(); }

    void await_suspend(std::coroutine_handle<> handle) {
        state_->continuation = handle;
        state_->cancel = start_(Completion<T>(state_, scheduler_));
        // The stop callback may run on any thread; cancelling happens on the scheduler's.
        stop_callback_.emplace(stop_, [state = state_, &scheduler = scheduler_]() {
            scheduler.post([state]() { state->cancel_now(); });
        });
    }

    [[nodiscard]] T await_resume() {
        if (!state_->outcome.has_value()) {
            throw Error::cancelled(); // stopped before it began
        }
        if (auto* error = std::get_if<Error>(&*state_->outcome)) {
            throw std::move(*error);
        }
        if constexpr (!std::is_void_v<T>) {
            return std::move(std::get<0>(*state_->outcome));
        }
    }

private:
    Scheduler& scheduler_;
    std::stop_token stop_;
    Start start_;
    std::shared_ptr<detail::AsyncOpState<T>> state_;
    std::optional<std::stop_callback<std::function<void()>>> stop_callback_;
};

/// Bridges a callback-driven operation into a coroutine.
///
/// `start(Completion<T>)` begins the operation and returns a `std::move_only_function<void()>`
/// that cancels it. The callbacks it registers call `set_value` / `set_done` / `set_error` on the
/// `Completion`, from any thread. The coroutine resumes on `scheduler` with the result, or with
/// `ErrorKind::Cancelled` as soon as `stop` is requested (the cancel function runs first). If the
/// coroutine is destroyed while the operation is in flight, the cancel function runs and a
/// completion that arrives later is ignored.
template <typename T, typename Start>
[[nodiscard]] Task<T> await_callback(Scheduler& scheduler, std::stop_token stop, Start start) {
    if constexpr (std::is_void_v<T>) {
        co_await CallbackAwaiter<T, Start>(scheduler, std::move(stop), std::move(start));
    } else {
        co_return co_await CallbackAwaiter<T, Start>(scheduler, std::move(stop), std::move(start));
    }
}

} // namespace lunebar::core
