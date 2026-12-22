#pragma once

#include "lunebar/core/async_op.hpp"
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
        co_return co_await await_callback<Result>(
            scheduler, std::move(stop),
            [this, work = std::move(work)](const Completion<Result>& done) mutable {
                // Set on cancel: a job still queued is skipped (one already running finishes
                // and its late completion is dropped).
                auto cancelled = std::make_shared<std::atomic<bool>>(false);
                const bool accepted = enqueue([done, cancelled, fn = std::move(work)]() mutable {
                    if (cancelled->load(std::memory_order_acquire)) {
                        return;
                    }
                    try {
                        if constexpr (std::is_void_v<Result>) {
                            fn();
                            done.set_done();
                        } else {
                            done.set_value(fn());
                        }
                    } catch (...) {
                        done.set_error(current_exception_as_error());
                    }
                });
                if (!accepted) {
                    throw Error::failed("thread pool is shutting down");
                }
                return [cancelled]() { cancelled->store(true, std::memory_order_release); };
            });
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
