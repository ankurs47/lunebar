#include "lunebar/services/system/monitor.hpp"

#include "lunebar/core/log.hpp"

#include <utility>

namespace lunebar::services::system {

std::shared_ptr<Monitor> Monitor::make(core::Scheduler& scheduler, core::ThreadPool& pool,
                                       Units units) {
    return std::shared_ptr<Monitor>(new Monitor(scheduler, pool, units));
}

Monitor::Monitor(core::Scheduler& scheduler, core::ThreadPool& pool, Units units)
    : scheduler_(scheduler), pool_(pool), units_(units) {
}

Monitor::~Monitor() = default;

void Monitor::arm(std::chrono::milliseconds delay, std::function<void(Monitor&)> then) {
    timer_ = core::ScopedTimer(
        scheduler_, scheduler_.after(delay, [weak = weak_from_this(), then = std::move(then)] {
            if (const auto self = weak.lock()) {
                then(*self);
            }
        }));
}

// Reads now and again shortly, then every interval.
void Monitor::start() {
    repeating_ = false;
    ++generation_;
    reading_ = false;
    tick();
    arm(kSecondRead, [](Monitor& self) {
        self.tick();
        self.repeat();
    });
}

void Monitor::repeat() {
    repeating_ = true;
    arm(interval_, [](Monitor& self) {
        self.tick();
        self.repeat();
    });
}

// The last reading goes too: a start mustn't compare against one from before the stop.
void Monitor::stop() {
    timer_.reset();
    repeating_ = false;
    ++generation_;
    reading_ = false;
    last_.reset();
}

Wanted Monitor::wanted() const {
    const bool disks_due = !disks_read_ || scheduler_.now() - *disks_read_ >= kDiskPeriod;
    return {.cores = follow_.details,
            .disks = follow_.details && disks_due,
            .processes = follow_.processes,
            .model = !model_read_};
}

core::Task<void> Monitor::read_in_background(std::stop_token stop, std::weak_ptr<Monitor> weak,
                                             core::ThreadPool* pool, core::Scheduler* scheduler,
                                             Wanted wanted, std::uint64_t generation) {
    std::shared_ptr<Monitor> self;
    try {
        const auto now = co_await pool->run(*scheduler, stop, [wanted] { return read(wanted); });
        self = weak.lock();
        if (self) {
            self->received(generation, now);
        }
    } catch (const std::exception& error) {
        core::log_warn("system", "a reading failed: {}", error.what());
        // A read that failed (a parser on odd input) frees the next tick.
        self = weak.lock();
        if (self && generation == self->generation_) {
            self->reading_ = false;
        }
    }
    // A listener may have dropped the last other owner: the monitor owns the scope this coroutine
    // runs in, so it must not be destroyed from here.
    if (self) {
        scheduler->post([keep = std::move(self)] {});
    }
}

void Monitor::tick() {
    if (std::exchange(reading_, true)) {
        return;
    }
    tasks_.spawn(&Monitor::read_in_background, weak_from_this(), &pool_, &scheduler_, wanted(),
                 generation_);
}

void Monitor::received(std::uint64_t generation, const Reading& now) {
    if (generation != generation_) {
        return;
    }
    reading_ = false;
    if (now.disks) {
        disks_read_ = scheduler_.now();
    }
    model_read_ = true;
    update(snapshot_, last_ ? &*last_ : nullptr, now, units_);
    last_ = now;
    notifier_.notify();
}

void Monitor::follow(const Follow& follow) {
    const auto old = std::exchange(follow_, follow);
    if (follow == old) {
        return;
    }
    if (!follow.any()) {
        stop();
        return;
    }
    // Reading after a stop: the history would join across the gap. While any feed runs every
    // tick reads the CPU, so a feed added to a running one keeps it.
    if (!old.any()) {
        snapshot_.cpu_history.clear();
    }
    // A feed added reads at once, a dropdown opening wants its values now; one dropped waits.
    const bool added = (follow.details && !old.details) || (follow.processes && !old.processes);
    if (!old.any() || added) {
        start();
    }
}

void Monitor::set_interval(std::chrono::milliseconds every) {
    interval_ = every;
    // During a start's quick second read the new interval applies once it's done.
    if (repeating_) {
        repeat();
    }
}

} // namespace lunebar::services::system
