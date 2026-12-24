#pragma once

#include "lunebar/core/scheduler.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace lunebar::services::network {

/// One reading of an interface's counters.
struct Counters {
    std::uint64_t rx = 0;
    std::uint64_t tx = 0;
    core::Clock::time_point at;

    [[nodiscard]] bool operator==(const Counters&) const = default;
};

/// The primary link's rates (the `rates` feed): bytes per second between two readings. A new
/// interface, or a counter that went backwards (the interface was reset), starts over.
class Rates {
public:
    /// The rates since the last reading of `device` (receive, transmit), or none for its first
    /// reading.
    [[nodiscard]] std::optional<std::pair<double, double>> next(std::string_view device,
                                                                const Counters& now);
    void reset();

private:
    std::optional<std::string> device_;
    std::optional<Counters> last_;
};

/// Reads `device`'s counters from sysfs; none when it has none (gone, or virtual). Blocks: run it
/// on the thread pool.
[[nodiscard]] std::optional<Counters>
read_counters(const std::string& device, const std::filesystem::path& root = "/sys/class/net");

} // namespace lunebar::services::network
