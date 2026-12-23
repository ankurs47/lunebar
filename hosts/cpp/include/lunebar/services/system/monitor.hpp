#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/services/system/reading.hpp"
#include "lunebar/services/system/snapshot.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace lunebar::services::system {

/// The real backend. While a feed runs it reads every `interval` on the thread pool, one read at
/// a time; a start reads twice 250 ms apart, so CPU usage (a change between readings) shows at
/// once. Starting after a stop clears the history, so a gap isn't drawn as continuous. Disks are
/// read every 30 s while `details` runs; stopping keeps the last values and drops replies still
/// out.
class Monitor final : public Backend, public std::enable_shared_from_this<Monitor> {
public:
    static constexpr std::chrono::milliseconds kSecondRead{250};
    static constexpr std::chrono::seconds kDiskPeriod{30};

    [[nodiscard]] static std::shared_ptr<Monitor> make(core::Scheduler& scheduler,
                                                       core::ThreadPool& pool,
                                                       Units units = Units::of_this_machine());
    ~Monitor() override;

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const Follow& follow) override;
    [[nodiscard]] Snapshot snapshot() const override { return snapshot_; }
    void set_interval(std::chrono::milliseconds every) override;

    /// Whether a timer is pending: tests look at it after a stop.
    [[nodiscard]] bool timer_pending() const noexcept { return timer_.active(); }

private:
    Monitor(core::Scheduler& scheduler, core::ThreadPool& pool, Units units);

    void start();
    void stop();
    void tick();
    void repeat();
    void arm(std::chrono::milliseconds delay, std::function<void(Monitor&)> then);
    [[nodiscard]] Wanted wanted() const;
    void received(std::uint64_t generation, const Reading& now);

    static core::Task<void> read_in_background(std::stop_token stop, std::weak_ptr<Monitor> weak,
                                               core::ThreadPool* pool, core::Scheduler* scheduler,
                                               Wanted wanted, std::uint64_t generation);

    core::Scheduler& scheduler_;
    core::ThreadPool& pool_;
    Units units_;
    Follow follow_;
    std::chrono::milliseconds interval_ = kDefaultInterval;
    core::ScopedTimer timer_;
    /// The timer ticks every interval, past a start's quick second read.
    bool repeating_ = false;
    /// Bumped on each start and stop: replies for an older one are dropped.
    std::uint64_t generation_ = 0;
    bool reading_ = false;
    std::optional<Reading> last_;
    std::optional<core::Clock::time_point> disks_read_;
    /// A reading asked for the model: it doesn't change, and ARM has none to find again.
    bool model_read_ = false;
    Snapshot snapshot_;
    Notifier notifier_;
    core::TaskScope tasks_;
};

} // namespace lunebar::services::system
