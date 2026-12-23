#pragma once

#include "lunebar/services/system/snapshot.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace lunebar::services::system {

/// One process at one scan: CPU time used so far and resident pages.
struct Sample {
    std::string name;
    std::uint64_t ticks = 0;
    std::uint64_t pages = 0;

    bool operator==(const Sample&) const = default;
};

using Scan = std::unordered_map<std::uint32_t, Sample>;

/// How many processes are listed.
inline constexpr std::size_t kListed = 5;

/// The sample in one `/proc/<pid>/stat`; the name may hold spaces and parentheses.
[[nodiscard]] std::optional<Sample> parse_process_stat(std::string_view text);
/// Every process under `proc` (a `/proc`), by pid.
[[nodiscard]] Scan scan(const std::filesystem::path& proc);
/// The busiest over the seconds between two scans, most CPU first (then most memory). A process
/// that is new, or whose pid was reused for another name, counts from now.
[[nodiscard]] std::vector<Process> busiest(const Scan& before, const Scan& after, double seconds,
                                           std::uint64_t ticks_per_second, std::uint64_t page);

} // namespace lunebar::services::system
