#include "lunebar/services/system/processes.hpp"

#include "lunebar/core/files.hpp"

#include <algorithm>
#include <charconv>
#include <compare>
#include <limits>
#include <ranges>
#include <system_error>

namespace lunebar::services::system {

namespace {

using namespace std::string_view_literals;

std::optional<std::uint64_t> number(std::string_view text) {
    std::uint64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::uint32_t> pid_of(const std::string& name) {
    const auto pid = number(name);
    if (!pid || *pid > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(*pid);
}

} // namespace

std::optional<Sample> parse_process_stat(std::string_view text) {
    // `pid (comm) state ...`: comm may hold anything, so it ends at the last `)`.
    const auto open = text.find('(');
    const auto close = text.rfind(')');
    if (open == std::string_view::npos || close == std::string_view::npos || close < open) {
        return std::nullopt;
    }
    std::vector<std::string_view> fields;
    for (const auto field : std::views::split(text.substr(close + 1), ' ')) {
        if (!field.empty()) {
            fields.emplace_back(field.begin(), field.end());
        }
    }
    // Field 3 is the state, so field 14 (utime), 15 (stime) and 24 (rss) are at 11, 12 and 21.
    constexpr std::size_t utime_at = 11;
    constexpr std::size_t stime_at = 12;
    constexpr std::size_t rss_at = 21;
    if (fields.size() <= rss_at) {
        return std::nullopt;
    }
    const auto user = number(fields[utime_at]);
    const auto system = number(fields[stime_at]);
    // The kernel can report a negative rss for a moment; that is no pages.
    const auto pages = number(fields[rss_at].starts_with('-') ? "0"sv : fields[rss_at]);
    if (!user || !system || !pages) {
        return std::nullopt;
    }
    return Sample{.name = std::string(text.substr(open + 1, close - open - 1)),
                  .ticks = *user + *system,
                  .pages = *pages};
}

Scan scan(const std::filesystem::path& proc) {
    Scan found;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(proc, error)) {
        const auto pid = pid_of(entry.path().filename().string());
        if (!pid) {
            continue;
        }
        // A process that ended since the listing is just skipped.
        if (const auto text = core::read_text_file((entry.path() / "stat").string())) {
            if (auto sample = parse_process_stat(*text)) {
                found.emplace(*pid, std::move(*sample));
            }
        }
    }
    return found;
}

std::vector<Process> busiest(const Scan& before, const Scan& after, double seconds,
                             std::uint64_t ticks_per_second, std::uint64_t page) {
    std::vector<Process> found;
    found.reserve(after.size());
    for (const auto& [pid, sample] : after) {
        const auto earlier = before.find(pid);
        const auto start = earlier != before.end() && earlier->second.name == sample.name
                               ? earlier->second.ticks
                               : sample.ticks;
        const auto used = static_cast<double>(sample.ticks > start ? sample.ticks - start : 0) /
                          static_cast<double>(ticks_per_second);
        found.push_back({.pid = pid,
                         .name = sample.name,
                         .cpu = seconds > 0.0 ? used / seconds * 100.0 : 0.0,
                         .memory = sample.pages * page});
    }
    std::ranges::sort(found, [](const Process& a, const Process& b) {
        if (const auto order = b.cpu <=> a.cpu; std::is_neq(order)) {
            return std::is_lt(order);
        }
        return a.memory > b.memory;
    });
    found.resize(std::min(found.size(), kListed));
    return found;
}

} // namespace lunebar::services::system
