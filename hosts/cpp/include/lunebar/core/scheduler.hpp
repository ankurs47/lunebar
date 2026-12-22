#pragma once

#include <chrono>
#include <cstdint>
#include <functional>

namespace lunebar::core {

using TimerId = std::uint64_t;
using Clock = std::chrono::steady_clock;

/// When an idle job runs relative to other work, as in GLib: `BeforeDraw` runs ahead of the
/// frame (what the reactive flush wants), `Default` once the loop has nothing else due, `Low`
/// after that.
enum class IdlePriority { BeforeDraw, Default, Low };

/// Virtual timer and main-loop scheduler interface (`GlibScheduler` in prod, `FakeScheduler` in
/// tests).
class Scheduler {
public:
    virtual ~Scheduler() = default;

    [[nodiscard]] virtual Clock::time_point now() const = 0;
    virtual void post(std::move_only_function<void()> fn) = 0;
    /// Runs `fn` when the loop is idle; `cancel_timer` removes it before it runs.
    [[nodiscard]] virtual TimerId idle(IdlePriority priority,
                                       std::move_only_function<void()> fn) = 0;
    [[nodiscard]] virtual TimerId after(std::chrono::milliseconds delay,
                                        std::move_only_function<void()> fn) = 0;
    virtual void cancel_timer(TimerId id) = 0;
};

/// RAII handle that cancels a scheduled timer on destruction.
class ScopedTimer {
public:
    ScopedTimer() = default;
    ScopedTimer(Scheduler& scheduler, TimerId id) noexcept : scheduler_(&scheduler), id_(id) {}
    ~ScopedTimer() { reset(); }

    ScopedTimer(const ScopedTimer&) = delete;
    ScopedTimer& operator=(const ScopedTimer&) = delete;

    ScopedTimer(ScopedTimer&& other) noexcept : scheduler_(other.scheduler_), id_(other.id_) {
        other.scheduler_ = nullptr;
        other.id_ = 0;
    }

    ScopedTimer& operator=(ScopedTimer&& other) noexcept {
        if (this != &other) {
            reset();
            scheduler_ = other.scheduler_;
            id_ = other.id_;
            other.scheduler_ = nullptr;
            other.id_ = 0;
        }
        return *this;
    }

    void reset() noexcept {
        if (scheduler_ != nullptr && id_ != 0) {
            scheduler_->cancel_timer(id_);
        }
        scheduler_ = nullptr;
        id_ = 0;
    }

    [[nodiscard]] bool active() const noexcept { return scheduler_ != nullptr && id_ != 0; }

private:
    Scheduler* scheduler_ = nullptr;
    TimerId id_ = 0;
};

} // namespace lunebar::core
