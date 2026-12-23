#include "lunebar/testing/fake_scheduler.hpp"

#include "lunebar/core/assert.hpp"

#include <algorithm>
#include <utility>

namespace lunebar::testing {

void FakeScheduler::post(std::move_only_function<void()> fn) {
    {
        std::scoped_lock lock(post_mutex_);
        posts_.push_back(std::move(fn));
    }
    post_cv_.notify_all();
}

core::TimerId FakeScheduler::idle(core::IdlePriority priority, std::move_only_function<void()> fn) {
    const core::TimerId id = next_id_++;
    idles_.push_back(IdleEntry{.id = id, .priority = priority, .fn = std::move(fn)});
    return id;
}

core::TimerId FakeScheduler::after(std::chrono::milliseconds delay,
                                   std::move_only_function<void()> fn) {
    const core::TimerId id = next_id_++;
    const auto clamped = std::max(delay, std::chrono::milliseconds{0});
    timers_.push_back(TimerEntry{.id = id, .fire_at = now_ + clamped, .fn = std::move(fn)});
    return id;
}

void FakeScheduler::cancel_timer(core::TimerId id) {
    std::erase_if(idles_, [id](const IdleEntry& entry) { return entry.id == id; });
    std::erase_if(timers_, [id](const TimerEntry& entry) { return entry.id == id; });
}

std::size_t FakeScheduler::pending_posts() const {
    std::scoped_lock lock(post_mutex_);
    return posts_.size() + idles_.size();
}

void FakeScheduler::run_until_idle() {
    while (true) {
        std::move_only_function<void()> next_post;
        {
            std::scoped_lock lock(post_mutex_);
            if (!posts_.empty()) {
                next_post = std::move(posts_.front());
                posts_.pop_front();
            }
        }
        if (next_post) {
            next_post();
            continue;
        }
        if (!idles_.empty()) {
            // The most urgent priority first, in the order queued within one.
            const auto next = std::ranges::min_element(
                idles_, {}, [](const IdleEntry& entry) { return entry.priority; });
            auto fn = std::move(next->fn);
            idles_.erase(next);
            fn();
            continue;
        }
        break;
    }
}

bool FakeScheduler::wait_and_drain(std::chrono::milliseconds limit) {
    {
        std::unique_lock lock(post_mutex_);
        if (!post_cv_.wait_for(lock, limit, [this]() { return !posts_.empty(); })) {
            return false;
        }
    }
    run_until_idle();
    return true;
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
