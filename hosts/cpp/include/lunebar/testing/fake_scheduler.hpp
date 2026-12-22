#pragma once

#include "lunebar/core/scheduler.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <vector>

namespace lunebar::testing {

/// Deterministic virtual-time `core::Scheduler` for fast, flake-free Catch2 tests.
/// `post()` is thread-safe so worker threads (e.g. `core::ThreadPool`) can post completions
/// cleanly.
class FakeScheduler final : public core::Scheduler {
public:
    FakeScheduler() = default;

    [[nodiscard]] core::Clock::time_point now() const override { return now_; }
    void post(std::move_only_function<void()> fn) override;
    [[nodiscard]] core::TimerId idle(core::IdlePriority priority,
                                     std::move_only_function<void()> fn) override;
    [[nodiscard]] core::TimerId after(std::chrono::milliseconds delay,
                                      std::move_only_function<void()> fn) override;
    void cancel_timer(core::TimerId id) override;

    /// Runs all currently queued `post()` and `idle()` callbacks until both queues are empty.
    void run_until_idle();

    /// Blocks up to `limit` until at least one `post()` callback is queued (for worker-thread
    /// tests), then drains pending callbacks. Returns `true` if a post arrived before `limit`.
    bool wait_and_drain(std::chrono::milliseconds limit);

    /// Advances virtual time by `delta`, firing due timers in chronological order and draining
    /// posted/idle callbacks after each timer.
    void advance(std::chrono::milliseconds delta);

    [[nodiscard]] std::size_t pending_timers() const noexcept { return timers_.size(); }
    [[nodiscard]] std::size_t pending_posts() const;

private:
    struct TimerEntry {
        core::TimerId id = 0;
        core::Clock::time_point fire_at;
        std::move_only_function<void()> fn;
    };

    struct IdleEntry {
        core::TimerId id = 0;
        core::IdlePriority priority = core::IdlePriority::Default;
        std::move_only_function<void()> fn;
    };

    core::Clock::time_point now_{};
    core::TimerId next_id_ = 1;
    mutable std::mutex post_mutex_;
    std::condition_variable post_cv_;
    std::deque<std::move_only_function<void()>> posts_;
    std::vector<IdleEntry> idles_;
    std::vector<TimerEntry> timers_;
};

} // namespace lunebar::testing
