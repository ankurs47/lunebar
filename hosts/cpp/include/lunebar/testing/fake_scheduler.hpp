#pragma once

#include "lunebar/core/scheduler.hpp"

#include <chrono>
#include <cstddef>
#include <deque>
#include <vector>

namespace lunebar::testing {

/// Deterministic virtual-time `core::Scheduler` for fast, flake-free Catch2 tests.
class FakeScheduler final : public core::Scheduler {
public:
    FakeScheduler() = default;

    [[nodiscard]] core::Clock::time_point now() const override { return now_; }
    void post(std::move_only_function<void()> fn) override;
    void idle(std::move_only_function<void()> fn) override;
    [[nodiscard]] core::TimerId after(std::chrono::milliseconds delay,
                                      std::move_only_function<void()> fn) override;
    void cancel_timer(core::TimerId id) override;

    /// Runs all currently queued `post()` and `idle()` callbacks until both queues are empty.
    void run_until_idle();

    /// Advances virtual time by `delta`, firing due timers in chronological order and draining
    /// posted/idle callbacks after each timer.
    void advance(std::chrono::milliseconds delta);

    [[nodiscard]] std::size_t pending_timers() const noexcept { return timers_.size(); }
    [[nodiscard]] std::size_t pending_posts() const noexcept {
        return posts_.size() + idles_.size();
    }

private:
    struct TimerEntry {
        core::TimerId id = 0;
        core::Clock::time_point fire_at;
        std::move_only_function<void()> fn;
    };

    core::Clock::time_point now_{};
    core::TimerId next_id_ = 1;
    std::deque<std::move_only_function<void()>> posts_;
    std::deque<std::move_only_function<void()>> idles_;
    std::vector<TimerEntry> timers_;
};

} // namespace lunebar::testing
