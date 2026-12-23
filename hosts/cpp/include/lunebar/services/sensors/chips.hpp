#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/services/sensors/snapshot.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>

namespace lunebar::services::sensors {

/// The real backend. While followed it reads hwmon every `interval` on the thread pool, one read
/// at a time. Stopping keeps the last readings and drops a reply still out.
class Chips final : public Backend, public std::enable_shared_from_this<Chips> {
public:
    static constexpr auto kRoot = "/sys/class/hwmon";

    [[nodiscard]] static std::shared_ptr<Chips>
    make(core::Scheduler& scheduler, core::ThreadPool& pool, std::filesystem::path root = kRoot);

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const bool& follow) override;
    [[nodiscard]] Snapshot snapshot() const override { return snapshot_; }
    void set_interval(std::chrono::milliseconds every) override;

    /// Whether a timer is pending: tests look at it after a stop.
    [[nodiscard]] bool timer_pending() const noexcept { return timer_.active(); }

private:
    Chips(core::Scheduler& scheduler, core::ThreadPool& pool, std::filesystem::path root)
        : scheduler_(scheduler), pool_(pool), root_(std::move(root)) {}

    void start();
    void stop();
    void tick();
    void received(std::uint64_t generation, Snapshot snapshot);

    static core::Task<void> read_in_background(std::stop_token stop, std::weak_ptr<Chips> weak,
                                               core::ThreadPool* pool, core::Scheduler* scheduler,
                                               std::filesystem::path root,
                                               std::uint64_t generation);

    core::Scheduler& scheduler_;
    core::ThreadPool& pool_;
    std::filesystem::path root_;
    bool following_ = false;
    std::chrono::milliseconds interval_ = kDefaultInterval;
    core::ScopedTimer timer_;
    /// Bumped on each start and stop: a reply for an older one is dropped.
    std::uint64_t generation_ = 0;
    bool reading_ = false;
    Snapshot snapshot_;
    Notifier notifier_;
    core::TaskScope tasks_;
};

} // namespace lunebar::services::sensors
