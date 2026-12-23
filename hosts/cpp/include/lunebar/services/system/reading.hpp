#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/services/system/disks.hpp"
#include "lunebar/services/system/proc.hpp"
#include "lunebar/services/system/processes.hpp"
#include "lunebar/services/system/snapshot.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lunebar::services::system {

/// What a reading looks up besides the totals, which every one reads.
struct Wanted {
    bool cores = false;
    bool disks = false;
    bool processes = false;
    bool model = false;
};

/// What the machine said at one moment; `update` turns two of them into a snapshot.
struct Reading {
    core::Clock::time_point at;
    std::optional<Times> total;
    /// By core number: they are not dense when a core is offline.
    std::vector<std::pair<std::uint32_t, Times>> cores;
    /// One per core, none for a core without cpufreq; empty unless `Wanted::cores`.
    std::vector<std::optional<double>> frequencies;
    std::optional<Memory> memory;
    std::optional<std::array<double, 3>> load;
    std::optional<double> uptime;
    std::optional<std::string> model;
    std::optional<std::vector<Disk>> disks;
    std::optional<Scan> processes;
};

/// The machine's units, to turn jiffies and pages into seconds and bytes.
struct Units {
    std::uint64_t ticks_per_second = 100;
    std::uint64_t page = 4096;

    [[nodiscard]] static Units of_this_machine();
};

/// Reads /proc, cpufreq and the mounts. Blocking: run it off the main thread.
[[nodiscard]] Reading read(Wanted wanted);

/// Folds `now` into `snapshot`: what `now` could not read keeps its last value. `before` is the
/// reading before it, none after a start.
void update(Snapshot& snapshot, const Reading* before, const Reading& now, Units units);

} // namespace lunebar::services::system
