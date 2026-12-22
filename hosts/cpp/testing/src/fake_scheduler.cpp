#include "lunebar/testing/fake_scheduler.hpp"

#include "lunebar/core/assert.hpp"

#include <algorithm>
#include <utility>

namespace lunebar::testing {

void FakeScheduler::post(std::move_only_function<void()> fn) {
    posts_.push_back(std::move(fn));
}

void FakeScheduler::idle(std::move_only_function<void()> fn) {
    idles_.push_back(std::move(fn));
}

core::TimerId FakeScheduler::after(std::chrono::milliseconds delay,
                                   std::move_only_function<void()> fn) {
    const core::TimerId id = next_id_++;
    const auto clamped = std::max(delay, std::chrono::milliseconds{0});
    timers_.push_back(TimerEntry{.id = id, .fire_at = now_ + clamped, .fn = std::move(fn)});
    return id;
}

void FakeScheduler::cancel_timer(core::TimerId id) {
    std::erase_if(timers_, [id](const TimerEntry& entry) { return entry.id == id; });
}

void FakeScheduler::run_until_idle() {
    while (!posts_.empty() || !idles_.empty()) {
        while (!posts_.empty()) {
            auto fn = std::move(posts_.front());
            posts_.pop_front();
            fn();
        }
        if (!idles_.empty()) {
            auto fn = std::move(idles_.front());
            idles_.pop_front();
            fn();
        }
    }
}

void FakeScheduler::advance(std::chrono::milliseconds delta) {
    LUNEBAR_PRE(delta.count() >= 0, "FakeScheduler::advance requires a non-negative duration");
    const auto target = now_ + delta;
    run_until_idle();

    while (true) {
        auto best = timers_.end();
        for (auto it = timers_.begin(); it != timers_.end(); ++it) {
            if (it->fire_at > target) {
                continue;
            }
            if (best == timers_.end() || it->fire_at < best->fire_at ||
                (it->fire_at == best->fire_at && it->id < best->id)) {
                best = it;
            }
        }
        if (best == timers_.end()) {
            break;
        }
        now_ = best->fire_at;
        auto fn = std::move(best->fn);
        timers_.erase(best);
        fn();
        run_until_idle();
    }

    now_ = target;
    run_until_idle();
}

} // namespace lunebar::testing
