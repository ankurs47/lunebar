#pragma once

#include "lunebar/services/system/snapshot.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace lunebar::services::system {

/// The jiffies a CPU has spent: all of them, and those idle (iowait counts as idle).
struct Times {
    std::uint64_t total = 0;
    std::uint64_t idle = 0;

    bool operator==(const Times&) const = default;
};

/// The lines of /proc/stat that name a CPU.
struct CpuStat {
    Times total;
    /// Each core, in the file's order.
    std::vector<Times> cores;
};

/// The busy share, in percent, between two readings; none when no time passed or it went back.
[[nodiscard]] std::optional<double> usage(Times before, Times after);

[[nodiscard]] std::optional<CpuStat> parse_stat(std::string_view text);
/// Bytes; none without `MemAvailable` (kernels before 3.14).
[[nodiscard]] std::optional<Memory> parse_meminfo(std::string_view text);
[[nodiscard]] std::optional<std::array<double, 3>> parse_loadavg(std::string_view text);
/// Seconds since boot, from /proc/uptime.
[[nodiscard]] std::optional<double> parse_uptime(std::string_view text);
/// The first `model name`, its spaces squeezed; none on ARM.
[[nodiscard]] std::optional<std::string> parse_model(std::string_view text);
/// The numbers a list such as `0-3,6` names.
[[nodiscard]] std::vector<std::uint32_t> online(std::string_view list);

} // namespace lunebar::services::system
