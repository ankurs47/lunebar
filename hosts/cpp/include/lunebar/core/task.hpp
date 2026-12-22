#pragma once

#include "lunebar/core/assert.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/scheduler.hpp"

#include <chrono>
#include <concepts>
#include <coroutine>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace lunebar::core {

template <typename T = void> class Task;

namespace detail {

/// Rejects capturing coroutine lambdas whose implicit or by-reference `this` pointer would dangle
/// across `co_await`, while allowing free functions, captureless lambdas, and C++23 by-value
/// deducing-this closures (`[x](this auto self, ...) -> Task<void>`).
template <typename F, typename... Args>
[[nodiscard]] constexpr bool is_safe_coro_factory() noexcept {
    using Fn = std::decay_t<F>;
    if constexpr (std::is_empty_v<Fn> || std::is_function_v<std::remove_pointer_t<Fn>>) {
        return true;
    } else if constexpr (
        requires {
            static_cast<Task<void> (*)(Fn, std::stop_token, Args...)>(&Fn::template operator()<Fn>);
        } || requires { static_cast<Task<void> (*)(Fn, Args...)>(&Fn::template operator()<Fn>); } ||
        requires { static_cast<Task<void> (*)(Fn, std::stop_token, Args...)>(&Fn::operator()); } ||
        requires { static_cast<Task<void> (*)(Fn, Args...)>(&Fn::operator()); }) {
        return true;
    } else {
        return false;
    }
}

struct FinalTransfer {
    std::coroutine_handle<> continuation;

    [[nodiscard]] bool await_ready() const noexcept { return false; }
    [[nodiscard]] std::coroutine_handle<> await_suspend(std::coroutine_handle<>) const noexcept {
        return continuation ? continuation : std::noop_coroutine();
    }
    void await_resume() const noexcept {}
};

template <typename T> struct TaskPromiseBase {
    std::coroutine_handle<> continuation;
    std::exception_ptr exception;

    [[nodiscard]] std::suspend_always initial_suspend() const noexcept { return {}; }
    [[nodiscard]] FinalTransfer final_suspend() const noexcept { return {continuation}; }
    void unhandled_exception() noexcept { exception = std::current_exception(); }
};

template <typename T> struct TaskPromise : TaskPromiseBase<T> {
    std::optional<T> value;

    [[nodiscard]] Task<T> get_return_object() noexcept;

    template <typename U> void return_value(U&& val) { value.emplace(std::forward<U>(val)); }

    [[nodiscard]] T result() {
        if (this->exception) {
            std::rethrow_exception(this->exception);
        }
        LUNEBAR_ASSERT(value.has_value(), "Task<T> completed without returning a value");
        return std::move(*value);
    }
};

template <> struct TaskPromise<void> : TaskPromiseBase<void> {
    [[nodiscard]] Task<void> get_return_object() noexcept;
    void return_void() const noexcept {}

    void result() const {
        if (this->exception) {
            std::rethrow_exception(this->exception);
        }
    }
};

template <typename T> struct TaskPromise<T&> : TaskPromiseBase<T&> {
    T* value = nullptr;

    [[nodiscard]] Task<T&> get_return_object() noexcept;
    void return_value(T& val) noexcept { value = std::addressof(val); }

    [[nodiscard]] T& result() const {
        if (this->exception) {
            std::rethrow_exception(this->exception);
        }
        LUNEBAR_ASSERT(value != nullptr, "Task<T&> completed without returning a reference");
        return *value;
    }
};

} // namespace detail

/// Lazy C++20 coroutine task with symmetric transfer and exception propagation.
template <typename T> class [[nodiscard]] Task {
public:
    using promise_type = detail::TaskPromise<T>;
    using Handle = std::coroutine_handle<promise_type>;

    Task() = default;
    explicit Task(Handle handle) noexcept : handle_(handle) {}
    ~Task() {
        if (handle_) {
            handle_.destroy();
        }
    }

    Task(const Task&) = delete;
    Task& operator=(const Task&) = delete;

    Task(Task&& other) noexcept : handle_(std::exchange(other.handle_, {})) {}
    Task& operator=(Task&& other) noexcept {
        if (this != &other) {
            if (handle_) {
                handle_.destroy();
            }
            handle_ = std::exchange(other.handle_, {});
        }
        return *this;
    }

    struct Awaiter {
        Handle handle;

        explicit Awaiter(Handle h) noexcept : handle(h) {}
        ~Awaiter() {
            if (handle) {
                handle.destroy();
            }
        }

        Awaiter(const Awaiter&) = delete;
        Awaiter& operator=(const Awaiter&) = delete;
        Awaiter(Awaiter&& other) noexcept : handle(std::exchange(other.handle, {})) {}
        Awaiter& operator=(Awaiter&&) = delete;

        [[nodiscard]] bool await_ready() const noexcept { return !handle || handle.done(); }
        [[nodiscard]] std::coroutine_handle<>
        await_suspend(std::coroutine_handle<> caller) noexcept {
            handle.promise().continuation = caller;
            return handle;
        }
        [[nodiscard]] T await_resume() { return handle.promise().result(); }
    };

    [[nodiscard]] Awaiter operator co_await() && noexcept {
        LUNEBAR_PRE(handle_, "awaiting an empty or moved-from Task");
        return Awaiter{std::exchange(handle_, {})};
    }
    [[nodiscard]] bool valid() const noexcept { return static_cast<bool>(handle_); }

private:
    Handle handle_;
};

namespace detail {

template <typename T> Task<T> TaskPromise<T>::get_return_object() noexcept {
    return Task<T>(Task<T>::Handle::from_promise(*this));
}

inline Task<void> TaskPromise<void>::get_return_object() noexcept {
    return Task<void>(Task<void>::Handle::from_promise(*this));
}

template <typename T> Task<T&> TaskPromise<T&>::get_return_object() noexcept {
    return Task<T&>(Task<T&>::Handle::from_promise(*this));
}

} // namespace detail

/// Structured concurrency scope owning a `std::stop_source` and all spawned child tasks.
/// Destroying the scope requests stop and destroys any still-suspended child coroutines cleanly.
/// A child must not destroy its own scope: after an async resume the scope cannot tell which root
/// frame is on the stack, and would destroy it. Destroy the scope from outside (e.g. via a posted
/// callback).
class TaskScope {
public:
    using OnError = std::move_only_function<void(const Error&)>;

    TaskScope();
    ~TaskScope();

    TaskScope(const TaskScope&) = delete;
    TaskScope& operator=(const TaskScope&) = delete;
    TaskScope(TaskScope&&) = delete;
    TaskScope& operator=(TaskScope&&) = delete;

    [[nodiscard]] std::stop_token stop_token() const noexcept { return stop_source_.get_token(); }
    void request_stop() noexcept;

    void spawn(Task<void> task, OnError on_error = {});

    /// Spawns a coroutine factory with compile-time capture safety and optional `std::stop_token`
    /// injection. Arguments are forwarded directly into the coroutine frame before suspension.
    template <typename F, typename... Args>
        requires(!std::same_as<std::remove_cvref_t<F>, Task<void>>) &&
                (std::invocable<F, Args...> || std::invocable<F, std::stop_token, Args...>)
    void spawn(F&& fn, Args&&... args) {
        static_assert(
            detail::is_safe_coro_factory<F, Args...>(),
            "Capturing coroutine lambdas must use C++23 deducing-this (`[x](this auto self, ...) "
            "-> Task<void>`) or pass state as arguments to `spawn(fn, args...)` so captures do not "
            "dangle across co_await.");
        if constexpr (std::invocable<F, std::stop_token, Args...>) {
            spawn(std::invoke(std::forward<F>(fn), stop_token(), std::forward<Args>(args)...));
        } else {
            spawn(std::invoke(std::forward<F>(fn), std::forward<Args>(args)...));
        }
    }

    [[nodiscard]] std::size_t active_count() const noexcept;

private:
    struct State {
        std::unordered_map<std::uint64_t, std::coroutine_handle<>> active;
        std::uint64_t next_id = 1;
        std::uint64_t running_id = 0;
        bool closing = false;
    };

    struct RootTask {
        struct promise_type {
            std::shared_ptr<State> state;
            std::uint64_t id = 0;

            [[nodiscard]] RootTask get_return_object() noexcept {
                return RootTask{std::coroutine_handle<promise_type>::from_promise(*this)};
            }
            [[nodiscard]] std::suspend_always initial_suspend() const noexcept { return {}; }
            void return_void() const noexcept {}
            void unhandled_exception() const noexcept { std::terminate(); }

            struct FinalAwaiter {
                [[nodiscard]] bool await_ready() const noexcept { return false; }
                void await_suspend(std::coroutine_handle<promise_type> h) const noexcept {
                    auto& p = h.promise();
                    if (p.state) {
                        p.state->active.erase(p.id);
                    }
                    h.destroy();
                }
                void await_resume() const noexcept {}
            };

            [[nodiscard]] FinalAwaiter final_suspend() const noexcept { return {}; }
        };

        std::coroutine_handle<promise_type> handle;
    };

    static RootTask run_root(std::shared_ptr<State> state, std::uint64_t id, Task<void> task,
                             OnError on_error);

    std::stop_source stop_source_;
    std::shared_ptr<State> state_;
};

/// Suspends for `delay` on `scheduler`, cancelling promptly if `stop` is requested.
/// Throws `Error(ErrorKind::Cancelled)` when cancelled.
[[nodiscard]] Task<void> sleep_for(Scheduler& scheduler, std::chrono::milliseconds delay,
                                   std::stop_token stop);

/// Runs the task created by `make_task(child_stop)` with a mandatory `timeout` and linked parent
/// `stop_token`. If the timeout fires before completion, `child_stop` is requested and the call
/// fails with `ErrorKind::TimedOut`.
template <typename Fn>
auto within(Scheduler& scheduler, std::chrono::milliseconds timeout, std::stop_token parent_stop,
            Fn make_task) -> std::invoke_result_t<Fn, std::stop_token> {
    using ResultTask = std::invoke_result_t<Fn, std::stop_token>;
    using T = decltype(std::declval<ResultTask>().operator co_await().await_resume());

    if (parent_stop.stop_requested()) {
        throw Error::cancelled();
    }

    struct TimeoutState {
        std::stop_source child_stop;
        bool timed_out = false;
    };

    auto state = std::make_shared<TimeoutState>();
    std::stop_callback parent_link(parent_stop, [state]() { state->child_stop.request_stop(); });

    ScopedTimer timer(scheduler, scheduler.after(timeout, [state]() {
        state->timed_out = true;
        state->child_stop.request_stop();
    }));

    // The deadline passed and the parent didn't cancel: a child that ignored its stop token and
    // finished anyway still exceeded its time, so its result is dropped.
    const auto expired = [&state, &parent_stop]() {
        return state->timed_out && !parent_stop.stop_requested();
    };

    try {
        if constexpr (std::is_void_v<T>) {
            co_await make_task(state->child_stop.get_token());
            if (expired()) {
                throw Error::timed_out();
            }
            co_return;
        } else {
            T result = co_await make_task(state->child_stop.get_token());
            if (expired()) {
                throw Error::timed_out();
            }
            co_return std::forward<T>(result);
        }
    } catch (const Error& err) {
        if (err.kind() == ErrorKind::Cancelled && expired()) {
            throw Error::timed_out();
        }
        throw;
    }
}

} // namespace lunebar::core
