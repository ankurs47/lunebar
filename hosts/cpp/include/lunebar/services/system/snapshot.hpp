#pragma once

#include "lunebar/services/source.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::services::system {

/// One core: its number's name (`cpu3`), its usage over the last tick, its clock.
struct Core {
    std::string id;
    /// Percent; none until two readings.
    std::optional<double> usage;
    /// Hz; none without cpufreq (most VMs).
    std::optional<double> frequency;

    bool operator==(const Core&) const = default;
};

struct Memory {
    std::uint64_t total = 0;
    std::uint64_t available = 0;
    std::uint64_t cached = 0;
    std::uint64_t swap_total = 0;
    std::uint64_t swap_free = 0;

    bool operator==(const Memory&) const = default;
};

struct Disk {
    std::string mount;
    std::string device;
    std::string fs;
    std::uint64_t total = 0;
    std::uint64_t used = 0;
    std::uint64_t available = 0;

    bool operator==(const Disk&) const = default;
};

struct Process {
    std::uint32_t pid = 0;
    std::string name;
    /// Percent of one core.
    double cpu = 0;
    /// Resident bytes.
    std::uint64_t memory = 0;

    bool operator==(const Process&) const = default;
};

/// What the last readings found. Kept while stopped, so a feed that stops keeps its values;
/// `cpu_history` alone is cleared when reading starts again.
struct Snapshot {
    /// /proc/stat could be read.
    bool available = false;
    /// Percent of all cores; none until two readings.
    std::optional<double> cpu;
    /// The last `kHistory` values of `cpu`, oldest first.
    std::vector<double> cpu_history;
    std::optional<std::string> cpu_model;
    /// Online cores (hardware threads).
    std::optional<std::uint32_t> threads;
    std::optional<Memory> memory;
    std::optional<std::array<double, 3>> load;
    /// Seconds since boot.
    std::optional<double> uptime;
    /// By number.
    std::vector<Core> cores;
    /// The cores' average clock, Hz.
    std::optional<double> cpu_frequency;
    /// By mount path.
    std::vector<Disk> disks;
    /// The busiest, most first.
    std::vector<Process> processes;

    bool operator==(const Snapshot&) const = default;
};

/// How many readings `cpu_history` keeps.
inline constexpr std::size_t kHistory = 60;

/// How often to read, until `services.system.interval` says.
inline constexpr std::chrono::milliseconds kDefaultInterval{2000};

/// Which feeds run.
struct Follow {
    bool totals = false;
    bool details = false;
    bool processes = false;

    bool operator==(const Follow&) const = default;
    [[nodiscard]] bool any() const noexcept { return totals || details || processes; }
};

class Backend : public Source<Snapshot, Follow> {
public:
    /// How often to read (`services.system.interval`).
    virtual void set_interval(std::chrono::milliseconds every) = 0;
};

/// A backend for tests and `lunebar --test`: the test sets the readings and reads back which feeds
/// are followed. Its requests are the intervals set, in seconds.
class FakeBackend final : public FakeSource<Backend, Snapshot, Follow, double> {
public:
    void set_interval(std::chrono::milliseconds every) override {
        record(std::chrono::duration<double>(every).count());
    }
};

} // namespace lunebar::services::system
