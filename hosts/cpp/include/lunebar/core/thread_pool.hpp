#pragma once

#include "lunebar/core/error.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <atomic>
#include <condition_variable>
#include <coroutine>
#include <cstddef>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace lunebar::core {

/// Fixed-size worker thread pool for offloading blocking work and posting results back to a
/// `Scheduler`.
class ThreadPool {
public:
    explicit ThreadPool(std::size_t workers = default_worker_count());
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    [[nodiscard]] static std::size_t default_worker_count() noexcept;
    [[nodiscard]] std::size_t worker_count() const noexcept { return workers_.size(); }

    /// Enqueues a blocking job on a worker thread. Returns `false` if the pool is shutting down.
    bool enqueue(std::move_only_function<void()> job);

    /// Runs `work()` on a worker thread and resumes the awaiting coroutine on `scheduler`.
    /// Cancelling via `stop` resumes promptly with `ErrorKind::Cancelled`; destroying the awaiting
    /// coroutine while work is in flight safely discards the late completion.
    template <typename Fn>
    [[nodiscard]] auto run(Scheduler& scheduler, std::stop_token stop, Fn work)
        -> Task<std::invoke_result_t<Fn>> {
        using Result = std::invoke_result_t<Fn>;
        if (stop.stop_requested()) {
            throw Error::cancelled();
        }

        struct Empty {};
        struct RunState {
            std::atomic<bool> cancelled{false};
            std::atomic<bool> worker_finished{false};
            // Touched strictly on `scheduler`'s thread:
            bool destroyed = false;
            bool resumed = false;
            bool resumed_by_worker = false;
            std::coroutine_handle<> continuation;
            // Written only by the worker before `worker_finished.store(true, release)`:
            std::exception_ptr exception;
            std::conditional_t<std::is_void_v<Result>, Empty, std::optional<Result>> value;
        };

        struct RunAwaiter {
            ThreadPool& pool;
            Scheduler& scheduler;
            std::stop_token stop;
            Fn work;
            std::shared_ptr<RunState> state = std::make_shared<RunState>();
            std::unique_ptr<std::stop_callback<std::function<void()>>> stop_cb = nullptr;

            ~RunAwaiter() {
                state->destroyed = true;
                state->cancelled.store(true, std::memory_order_release);
                stop_cb.reset();
            }

            [[nodiscard]] bool await_ready() const noexcept { return stop.stop_requested(); }

            void await_suspend(std::coroutine_handle<> h) {
                state->continuation = h;
                auto st = state;
                auto* sched = &scheduler;

                stop_cb = std::make_unique<std::stop_callback<std::function<void()>>>(
                    stop, [st, sched]() {
                        st->cancelled.store(true, std::memory_order_release);
                        sched->post([st]() {
                            if (st->destroyed || st->resumed) {
                                return;
                            }
                            st->resumed = true;
                            st->resumed_by_worker = false;
                            st->continuation.resume();
                        });
                    });

                const bool accepted = pool.enqueue([st, sched, fn = std::move(work)]() mutable {
                    if (st->cancelled.load(std::memory_order_acquire)) {
                        return;
                    }
                    try {
                        if constexpr (std::is_void_v<Result>) {
                            fn();
                        } else {
                            st->value.emplace(fn());
                        }
                    } catch (...) {
                        st->exception = std::current_exception();
                    }
                    st->worker_finished.store(true, std::memory_order_release);
                    sched->post([st]() {
                        if (st->destroyed || st->resumed) {
                            return;
                        }
                        st->resumed = true;
                        st->resumed_by_worker = true;
                        st->continuation.resume();
                    });
                });

                if (!accepted) {
                    st->exception =
                        std::make_exception_ptr(Error::failed("thread pool is shutting down"));
                    st->worker_finished.store(true, std::memory_order_release);
                    sched->post([st]() {
                        if (st->destroyed || st->resumed) {
                            return;
                        }
                        st->resumed = true;
                        st->resumed_by_worker = true;
                        st->continuation.resume();
                    });
                }
            }

            Result await_resume() {
                if (!state->resumed_by_worker) {
                    throw Error::cancelled();
                }
                const bool done = state->worker_finished.load(std::memory_order_acquire);
                LUNEBAR_ASSERT(done, "worker completion resumed without release flag");
                if (state->exception) {
                    std::rethrow_exception(state->exception);
                }
                if constexpr (!std::is_void_v<Result>) {
                    LUNEBAR_ASSERT(state->value.has_value(),
                                   "ThreadPool::run completed without value");
                    return std::move(*state->value);
                }
            }
        };

        if constexpr (std::is_void_v<Result>) {
            co_await RunAwaiter{*this, scheduler, std::move(stop), std::move(work)};
        } else {
            co_return co_await RunAwaiter{*this, scheduler, std::move(stop), std::move(work)};
        }
    }

private:
    void worker_loop(const std::stop_token& stop);

    std::mutex mutex_;
    std::condition_variable_any cv_;
    std::deque<std::move_only_function<void()>> queue_;
    bool stopping_ = false;
    std::vector<std::jthread> workers_;
};

} // namespace lunebar::core
