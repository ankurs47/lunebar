#pragma once

#include "lunebar/core/scheduler.hpp"

#include <chrono>
#include <functional>

namespace lunebar::core {

/// Calls a function every `period` until stopped or destroyed, and nothing after: the scheduler's
/// timers fire once, so this re-arms one before each call. The function may stop the timer, or
/// free its owner.
class RepeatingTimer {
public:
    RepeatingTimer() = default;
    ~RepeatingTimer() = default;

    RepeatingTimer(const RepeatingTimer&) = delete;
    RepeatingTimer& operator=(const RepeatingTimer&) = delete;
    RepeatingTimer(RepeatingTimer&&) = delete;
    RepeatingTimer& operator=(RepeatingTimer&&) = delete;

    /// Starts calling `tick` every `period`, from one `period` from now; replaces any earlier.
    void start(Scheduler& scheduler, std::chrono::milliseconds period, std::function<void()> tick) {
        scheduler_ = &scheduler;
        period_ = period;
        tick_ = std::move(tick);
        arm();
    }

    void stop() noexcept { timer_.reset(); }
    [[nodiscard]] bool active() const noexcept { return timer_.active(); }

private:
    void arm() {
        timer_ = ScopedTimer(*scheduler_, scheduler_->after(period_, [this] {
            // Copied: the call may stop the timer, which frees `tick_`.
            const auto tick = tick_;
            arm();
            tick();
        }));
    }

    Scheduler* scheduler_ = nullptr;
    std::chrono::milliseconds period_{};
    std::function<void()> tick_;
    ScopedTimer timer_;
};

} // namespace lunebar::core
