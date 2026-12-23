#pragma once

#include "lunebar/core/async_op.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <memory>
#include <optional>
#include <stop_token>
#include <utility>
#include <vector>

namespace lunebar::core {

/// Async manual-reset event bridging callback-driven initialization (e.g. C state machines) into
/// coroutines. Timeout handling composes directly on top of `within()`.
class ReadyGate {
public:
    ReadyGate();
    ~ReadyGate();

    ReadyGate(const ReadyGate&) = delete;
    ReadyGate& operator=(const ReadyGate&) = delete;

    void mark_ready();
    void mark_failed(const Error& err);
    void reset();

    [[nodiscard]] bool is_ready() const noexcept;
    [[nodiscard]] std::size_t waiter_count() const noexcept;

    [[nodiscard]] Task<void> wait(Scheduler& scheduler, std::stop_token stop);
    [[nodiscard]] Task<void> wait(Scheduler& scheduler, std::chrono::milliseconds timeout,
                                  std::stop_token stop);

private:
    struct Waiter {
        std::uint64_t id;
        Completion<void> done;
    };

    struct State {
        enum class Status : std::uint8_t { Pending, Ready, Failed };
        Status status = Status::Pending;
        // An exception_ptr, so a waiter rethrows without copying an `Error` mid-throw.
        std::exception_ptr failure;
        std::uint64_t next_waiter_id = 0;
        std::vector<Waiter> waiters;
    };

    std::shared_ptr<State> state_;
};

/// Single-flight async initializer pairing readiness with the initialized resource `T`.
/// Concurrent callers await the same in-flight `init(stop)` coroutine and receive `T&` once ready.
/// If initialization fails or is cancelled, waiters receive the error and a subsequent call may
/// retry.
template <typename T> class AsyncOnce {
public:
    AsyncOnce() : state_(std::make_shared<State>()) {}
    ~AsyncOnce() = default;

    AsyncOnce(const AsyncOnce&) = delete;
    AsyncOnce& operator=(const AsyncOnce&) = delete;

    [[nodiscard]] bool is_ready() const noexcept { return state_->value.has_value(); }
    [[nodiscard]] bool is_in_flight() const noexcept { return state_->in_flight; }

    /// Pointer to the initialized value (const-propagating via deducing `this`), or null.
    [[nodiscard]] auto try_get(this auto& self) noexcept {
        auto& value = self.state_->value;
        return value.has_value() ? std::addressof(*value) : nullptr;
    }

    void reset() {
        state_->value.reset();
        if (!state_->in_flight) {
            state_->gate.reset();
        }
    }

    template <typename InitFn>
    [[nodiscard]] Task<T&> get(Scheduler& scheduler, std::chrono::milliseconds timeout,
                               std::stop_token stop, InitFn init) {
        auto st = state_;
        if (st->value.has_value()) {
            co_return *st->value;
        }
        if (stop.stop_requested()) {
            throw Error::cancelled();
        }

        if (st->in_flight) {
            co_await st->gate.wait(scheduler, timeout, std::move(stop));
            if (!st->value.has_value()) {
                throw Error::failed("async initializer reset before completion");
            }
            co_return *st->value;
        }

        st->in_flight = true;
        st->gate.reset();

        struct InFlightGuard {
            std::shared_ptr<State> state;
            bool settled = false;

            ~InFlightGuard() {
                if (!settled && state) {
                    state->in_flight = false;
                    state->gate.mark_failed(Error::cancelled("initializer cancelled"));
                }
            }
        } guard{st, false};

        try {
            T created = co_await within(scheduler, timeout, std::move(stop), std::move(init));
            st->value.emplace(std::move(created));
            st->in_flight = false;
            guard.settled = true;
            st->gate.mark_ready();
            co_return *st->value;
        } catch (...) {
            st->in_flight = false;
            guard.settled = true;
            st->gate.mark_failed(current_exception_as_error());
            throw;
        }
    }

private:
    struct State {
        std::optional<T> value;
        ReadyGate gate;
        bool in_flight = false;
    };

    std::shared_ptr<State> state_;
};

/// Delay before the `attempt`th retry (0-based) of a reconnect or surface recreation: `initial`,
/// doubling each attempt, capped at `max_delay`. Stateless: the caller owns the attempt count and
/// resets it on success.
[[nodiscard]] constexpr std::chrono::milliseconds
backoff_delay(unsigned attempt, std::chrono::milliseconds initial,
              std::chrono::milliseconds max_delay) noexcept {
    const auto cap = std::max(initial, max_delay);
    auto delay = initial;
    for (unsigned i = 0; i < attempt && delay < cap; ++i) {
        delay *= 2;
    }
    return std::min(delay, cap);
}

} // namespace lunebar::core
