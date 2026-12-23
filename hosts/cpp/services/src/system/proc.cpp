#include "lunebar/services/system/proc.hpp"

#include <algorithm>
#include <charconv>
#include <ranges>
#include <string>

namespace lunebar::services::system {

namespace {

using namespace std::string_view_literals;

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

// The runs of text between whitespace.
std::vector<std::string_view> words(std::string_view line) {
    std::vector<std::string_view> found;
    while (!(line = trimmed(line)).empty()) {
        std::size_t length = 0;
        while (length < line.size() && !is_space(line[length])) {
            ++length;
        }
        found.push_back(line.substr(0, length));
        line.remove_prefix(length);
    }
    return found;
}

std::vector<std::string_view> lines(std::string_view text) {
    std::vector<std::string_view> found;
    for (const auto line : std::views::split(text, '\n')) {
        found.emplace_back(line.begin(), line.end());
    }
    return found;
}

template <typename Number> std::optional<Number> number(std::string_view text) {
    Number value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

// `cpu  user nice system idle iowait irq softirq steal ...`; an old kernel has four columns.
std::optional<Times> times_of(const std::vector<std::string_view>& columns) {
    constexpr std::size_t required = 5; // the name, then user, nice, system and idle
    if (columns.size() < required) {
        return std::nullopt;
    }
    std::array<std::uint64_t, 8> jiffies{};
    for (std::size_t i = 0; i < jiffies.size() && i + 1 < columns.size(); ++i) {
        const auto value = number<std::uint64_t>(columns[i + 1]);
        if (!value) {
            return std::nullopt;
        }
        jiffies[i] = *value;
    }
    const auto [user, nice, system, idle, iowait, irq, softirq, steal] = jiffies;
    return Times{.total = user + nice + system + idle + iowait + irq + softirq + steal,
                 .idle = idle + iowait};
}

bool is_core_line(std::string_view name) {
    return name.size() > 3 && name.starts_with("cpu"sv) &&
           std::ranges::all_of(name.substr(3), [](char c) { return c >= '0' && c <= '9'; });
}

// A `/proc/meminfo` value in kB, as bytes.
std::optional<std::uint64_t> kilobytes(std::string_view text, std::string_view key) {
    for (const auto line : lines(text)) {
        const auto columns = words(line);
        if (columns.size() >= 2 && columns[0].size() == key.size() + 1 &&
            columns[0].starts_with(key) && columns[0].back() == ':') {
            const auto value = number<std::uint64_t>(columns[1]);
            return value ? std::optional(*value * 1024) : std::nullopt;
        }
    }
    return std::nullopt;
}

} // namespace

std::optional<double> usage(Times before, Times after) {
    if (after.total <= before.total || after.idle < before.idle) {
        return std::nullopt;
    }
    const auto total = after.total - before.total;
    const auto idle = std::min(after.idle - before.idle, total);
    return static_cast<double>(total - idle) * 100.0 / static_cast<double>(total);
}

std::optional<CpuStat> parse_stat(std::string_view text) {
    std::optional<CpuStat> found;
    for (const auto line : lines(text)) {
        const auto columns = words(line);
        if (columns.empty() || (columns[0] != "cpu"sv && !is_core_line(columns[0]))) {
            continue;
        }
        const auto times = times_of(columns);
        if (!times) {
            return std::nullopt;
        }
        if (columns[0] == "cpu"sv) {
            found = CpuStat{.total = *times, .cores = {}};
        } else if (found) {
            found->cores.push_back(*times);
        }
    }
    return found;
}

std::optional<Memory> parse_meminfo(std::string_view text) {
    const auto total = kilobytes(text, "MemTotal"sv);
    const auto available = kilobytes(text, "MemAvailable"sv);
    if (!total || !available) {
        return std::nullopt;
    }
    return Memory{.total = *total,
                  .available = *available,
                  .cached = kilobytes(text, "Cached"sv).value_or(0) +
                            kilobytes(text, "Buffers"sv).value_or(0),
                  .swap_total = kilobytes(text, "SwapTotal"sv).value_or(0),
                  .swap_free = kilobytes(text, "SwapFree"sv).value_or(0)};
}

std::optional<std::array<double, 3>> parse_loadavg(std::string_view text) {
    const auto columns = words(text);
    if (columns.size() < 3) {
        return std::nullopt;
    }
    std::array<double, 3> load{};
    for (std::size_t i = 0; i < load.size(); ++i) {
        const auto value = number<double>(columns[i]);
        if (!value) {
            return std::nullopt;
        }
        load[i] = *value;
    }
    return load;
}

std::optional<double> parse_uptime(std::string_view text) {
    const auto columns = words(text);
    return columns.empty() ? std::nullopt : number<double>(columns[0]);
}

std::optional<std::string> parse_model(std::string_view text) {
    for (const auto line : lines(text)) {
        if (!line.starts_with("model name"sv)) {
            continue;
        }
        const auto colon = line.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }
        std::string name;
        for (const auto word : words(line.substr(colon + 1))) {
            name += name.empty() ? "" : " ";
            name += word;
        }
        return name.empty() ? std::nullopt : std::optional(std::move(name));
    }
    return std::nullopt;
}

std::vector<std::uint32_t> online(std::string_view list) {
    std::vector<std::uint32_t> found;
    for (const auto part : std::views::split(list, ',')) {
        const auto range = trimmed(std::string_view(part.begin(), part.end()));
        const auto dash = range.find('-');
        const auto from = number<std::uint32_t>(range.substr(0, dash));
        const auto to =
            dash == std::string_view::npos ? from : number<std::uint32_t>(range.substr(dash + 1));
        // Counted wide: a range that ends at the largest number must not wrap around.
        for (std::uint64_t at = from.value_or(1); from && to && at <= *to; ++at) {
            found.push_back(static_cast<std::uint32_t>(at));
        }
    }
    return found;
}

} // namespace lunebar::services::system
