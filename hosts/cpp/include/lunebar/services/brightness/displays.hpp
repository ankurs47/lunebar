#pragma once

#include "lunebar/core/repeating_timer.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/services/brightness/backlight.hpp"
#include "lunebar/services/brightness/ddc.hpp"
#include "lunebar/services/brightness/snapshot.hpp"

#include <chrono>
#include <filesystem>
#include <memory>

namespace lunebar::services::brightness {

/// The real brightness backend. While followed, backlights are read from sysfs each second (sysfs
/// writes by other programs raise no event a plain process can watch without udev), and DDC/CI
/// monitors are found once with `ddcutil detect`, then read every 30 s, or every 2 s while `live`
/// is held. A failed read looks for the monitors again, which notices one unplugged. Stopping
/// keeps the last levels; what was in flight is abandoned.
class Displays final : public Backend, public std::enable_shared_from_this<Displays> {
public:
    static constexpr std::chrono::milliseconds kBacklightPeriod{1000};
    static constexpr std::chrono::milliseconds kDdcPeriod{30'000};
    static constexpr std::chrono::milliseconds kDdcLivePeriod{2000};

    /// `sys` is where sysfs is (tests give a folder of their own); backlights are written through
    /// logind on `bus`, monitors through `ddc`.
    [[nodiscard]] static std::shared_ptr<Displays> make(core::Scheduler& scheduler,
                                                        platform::dbus::Bus bus,
                                                        std::shared_ptr<Ddc> ddc,
                                                        std::filesystem::path sys = "/sys");

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const Follow& follow) override;
    [[nodiscard]] Snapshot snapshot() const override { return snapshot_; }

    Write set_level(const std::string& id, std::uint32_t level) override;
    void use_ddc(bool on) override;

private:
    struct DdcMonitor {
        Monitor found;
        std::optional<std::uint32_t> level;
        std::uint32_t max = 100;
        bool reading = false;
        /// Writes sent so far: a read started before the latest write is stale.
        std::uint64_t writes = 0;

        [[nodiscard]] Display display() const;
    };

    /// What exists only while levels are followed: dropping it stops the polling and abandons the
    /// detections and reads in flight.
    struct Session {
        core::RepeatingTimer backlight_timer;
        core::RepeatingTimer ddc_timer;
        /// A pointer, so turning DDC/CI off can drop the scope's tasks and start a fresh one.
        std::unique_ptr<core::TaskScope> ddc_tasks = std::make_unique<core::TaskScope>();
    };

    Displays(core::Scheduler& scheduler, platform::dbus::Bus bus, std::shared_ptr<Ddc> ddc,
             std::filesystem::path sys)
        : scheduler_(scheduler), bus_(std::move(bus)), ddc_(std::move(ddc)), sys_(std::move(sys)) {}

    void follow_now(const Follow& follow);
    void start_backlights();
    void refresh_backlights();
    void start_monitors(bool live);
    void detect();
    void detected(std::vector<Monitor> found);
    void keep_known(std::vector<Monitor> found);
    void read_monitors();
    void read_monitor(std::uint32_t bus);
    void monitor_read(std::uint32_t bus, std::uint64_t writes,
                      const std::optional<std::pair<std::uint32_t, std::uint32_t>>& read);
    DdcMonitor* monitor_on(std::uint32_t bus);
    void stop();
    void stop_ddc();
    void forget_reads();
    void publish();
    void monitor_written(std::uint32_t bus, std::uint64_t writes, std::uint32_t level);
    Write set_backlight(const std::string& name, std::uint32_t level);
    Write set_monitor(std::uint32_t bus, std::uint32_t level);

    static core::Task<void> detect_in(std::stop_token stop, std::weak_ptr<Displays> weak,
                                      std::shared_ptr<Ddc> ddc);
    static core::Task<void> read_in(std::stop_token stop, std::weak_ptr<Displays> weak,
                                    std::shared_ptr<Ddc> ddc, std::uint32_t bus,
                                    std::uint64_t writes);
    static Write write_backlight(core::Scheduler* scheduler, std::weak_ptr<Displays> weak,
                                 platform::dbus::Bus bus, std::optional<std::uint32_t> max,
                                 std::string name, std::uint32_t level);
    static Write write_monitor(std::weak_ptr<Displays> weak, std::shared_ptr<Ddc> ddc,
                               std::uint32_t bus,
                               std::optional<std::pair<std::uint32_t, std::uint64_t>> sent,
                               std::uint32_t level);

    core::Scheduler& scheduler_;
    platform::dbus::Bus bus_;
    std::shared_ptr<Ddc> ddc_;
    std::filesystem::path sys_;
    std::vector<Backlight> backlights_;
    std::vector<DdcMonitor> monitors_;
    Follow follow_;
    bool ddc_on_ = true;
    bool detecting_ = false;
    std::shared_ptr<Session> session_;
    Snapshot snapshot_;
    Notifier notifier_;
};

} // namespace lunebar::services::brightness
