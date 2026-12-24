#include "lunebar/services/sensors/chips.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/services/sensors/hwmon.hpp"

#include <utility>

namespace lunebar::services::sensors {

std::shared_ptr<Chips> Chips::make(core::Scheduler& scheduler, core::ThreadPool& pool,
                                   std::filesystem::path root) {
    return std::shared_ptr<Chips>(new Chips(scheduler, pool, std::move(root)));
}

void Chips::follow(const bool& follow) {
    if (std::exchange(following_, follow) == follow) {
        return;
    }
    if (follow) {
        start();
    } else {
        stop();
    }
}

void Chips::set_interval(std::chrono::milliseconds every) {
    interval_ = every;
    if (following_) {
        start();
    }
}

// Reads now, then every interval.
void Chips::start() {
    ++generation_;
    reading_ = false;
    tick();
}

void Chips::stop() {
    timer_.reset();
    ++generation_;
    reading_ = false;
}

void Chips::tick() {
    timer_ = core::ScopedTimer(scheduler_, scheduler_.after(interval_, [weak = weak_from_this()] {
        if (const auto self = weak.lock()) {
            self->tick();
        }
    }));
    if (std::exchange(reading_, true)) {
        return;
    }
    tasks_.spawn(&Chips::read_in_background, weak_from_this(), &pool_, &scheduler_, root_,
                 generation_);
}

core::Task<void> Chips::read_in_background(std::stop_token stop, std::weak_ptr<Chips> weak,
                                           core::ThreadPool* pool, core::Scheduler* scheduler,
                                           std::filesystem::path root, std::uint64_t generation) {
    std::shared_ptr<Chips> self;
    try {
        auto readings = co_await pool->run(*scheduler, stop,
                                           [root = std::move(root)] { return read_hwmon(root); });
        self = weak.lock();
        if (self) {
            self->received(generation, Snapshot{.readings = std::move(readings)});
        }
    } catch (const std::exception& error) {
        core::log_warn("sensors", "a reading failed: {}", error.what());
        self = weak.lock();
        if (self && generation == self->generation_) {
            self->reading_ = false;
        }
    }
    // A listener may have dropped the last other owner: the scope this runs in must not be
    // destroyed from here.
    if (self) {
        scheduler->post([keep = std::move(self)] {});
    }
}

void Chips::received(std::uint64_t generation, Snapshot snapshot) {
    if (generation != generation_) {
        return;
    }
    reading_ = false;
    if (snapshot_ != snapshot) {
        snapshot_ = std::move(snapshot);
        notifier_.notify();
    }
}

} // namespace lunebar::services::sensors
