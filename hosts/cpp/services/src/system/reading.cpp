#include "lunebar/services/system/reading.hpp"

#include "lunebar/core/files.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numeric>
#include <unistd.h>

namespace lunebar::services::system {

namespace {

constexpr auto kCpus = "/sys/devices/system/cpu";

// The cores' numbers: those online, when the list agrees with /proc/stat, else counted from 0.
std::vector<std::pair<std::uint32_t, Times>> numbered(const std::optional<CpuStat>& stat) {
    std::vector<std::pair<std::uint32_t, Times>> found;
    if (!stat) {
        return found;
    }
    const auto list = core::read_text_file(std::string(kCpus) + "/online");
    const auto numbers = list ? online(*list) : std::vector<std::uint32_t>{};
    const bool agrees = numbers.size() == stat->cores.size();
    for (std::uint32_t i = 0; i < stat->cores.size(); ++i) {
        found.emplace_back(agrees ? numbers[i] : i, stat->cores[i]);
    }
    return found;
}

std::optional<double> frequency(std::uint32_t core) {
    const auto text = core::read_text_file(std::string(kCpus) + "/cpu" + std::to_string(core) +
                                           "/cpufreq/scaling_cur_freq");
    if (!text) {
        return std::nullopt;
    }
    double khz = 0;
    const auto [end, error] = std::from_chars(text->data(), text->data() + text->size(), khz);
    // `from_chars` accepts "nan" and "inf": one would poison the average.
    return error == std::errc{} && std::isfinite(khz) ? std::optional(khz * 1000.0) : std::nullopt;
}

std::vector<Disk> read_disks() {
    std::vector<Disk> found;
    for (const auto& mount : mounts(core::read_text_file("/proc/self/mounts").value_or(""))) {
        if (auto disk = sizes(mount)) {
            found.push_back(std::move(*disk));
        }
    }
    return found;
}

template <typename T> void keep(std::optional<T>& slot, std::optional<T> fresh) {
    if (fresh) {
        slot = std::move(fresh);
    }
}

std::vector<Core> cores_of(const Reading* before, const Reading& now) {
    const auto earlier = [&](std::uint32_t number) -> std::optional<Times> {
        if (before == nullptr) {
            return std::nullopt;
        }
        const auto found =
            std::ranges::find(before->cores, number, &std::pair<std::uint32_t, Times>::first);
        return found == before->cores.end() ? std::nullopt : std::optional(found->second);
    };
    std::vector<Core> cores;
    for (std::size_t i = 0; i < now.cores.size(); ++i) {
        const auto& [number, times] = now.cores[i];
        const auto before_times = earlier(number);
        cores.push_back(
            {.id = "cpu" + std::to_string(number),
             .usage = before_times ? usage(*before_times, times) : std::nullopt,
             .frequency = i < now.frequencies.size() ? now.frequencies[i] : std::nullopt});
    }
    return cores;
}

std::optional<double> average(const std::vector<std::optional<double>>& values) {
    double sum = 0;
    std::size_t count = 0;
    for (const auto& value : values) {
        if (value) {
            sum += *value;
            ++count;
        }
    }
    return count > 0 ? std::optional(sum / static_cast<double>(count)) : std::nullopt;
}

void update_cpu(Snapshot& snapshot, const Reading* before, const Reading& now) {
    snapshot.available = now.total.has_value();
    const auto cpu = before != nullptr && before->total && now.total
                         ? usage(*before->total, *now.total)
                         : std::nullopt;
    if (!cpu) {
        return;
    }
    snapshot.cpu = cpu;
    snapshot.cpu_history.push_back(*cpu);
    if (snapshot.cpu_history.size() > kHistory) {
        snapshot.cpu_history.erase(snapshot.cpu_history.begin(),
                                   snapshot.cpu_history.end() -
                                       static_cast<std::ptrdiff_t>(kHistory));
    }
}

void update_processes(Snapshot& snapshot, const Reading* before, const Reading& now, Units units) {
    if (before == nullptr || !before->processes || !now.processes) {
        return;
    }
    const auto seconds = std::chrono::duration<double>(now.at - before->at).count();
    snapshot.processes =
        busiest(*before->processes, *now.processes, seconds, units.ticks_per_second, units.page);
}

} // namespace

Units Units::of_this_machine() {
    return {.ticks_per_second = static_cast<std::uint64_t>(std::max(::sysconf(_SC_CLK_TCK), 1L)),
            .page = static_cast<std::uint64_t>(std::max(::sysconf(_SC_PAGESIZE), 1L))};
}

Reading read(Wanted wanted) {
    const auto text = [](const char* path) { return core::read_text_file(path).value_or(""); };
    const auto stat = parse_stat(text("/proc/stat"));
    Reading reading;
    reading.at = core::Clock::now();
    reading.total = stat ? std::optional(stat->total) : std::nullopt;
    reading.cores = numbered(stat);
    if (wanted.cores) {
        for (const auto& [number, times] : reading.cores) {
            reading.frequencies.push_back(frequency(number));
        }
    }
    reading.memory = parse_meminfo(text("/proc/meminfo"));
    reading.load = parse_loadavg(text("/proc/loadavg"));
    reading.uptime = parse_uptime(text("/proc/uptime"));
    if (wanted.model) {
        reading.model = parse_model(text("/proc/cpuinfo"));
    }
    if (wanted.disks) {
        reading.disks = read_disks();
    }
    if (wanted.processes) {
        reading.processes = scan("/proc");
    }
    return reading;
}

void update(Snapshot& snapshot, const Reading* before, const Reading& now, Units units) {
    update_cpu(snapshot, before, now);
    if (!now.cores.empty()) {
        snapshot.threads = static_cast<std::uint32_t>(now.cores.size());
    }
    keep(snapshot.memory, now.memory);
    keep(snapshot.load, now.load);
    keep(snapshot.uptime, now.uptime);
    keep(snapshot.cpu_model, now.model);
    if (!now.frequencies.empty()) {
        snapshot.cores = cores_of(before, now);
        snapshot.cpu_frequency = average(now.frequencies);
    }
    if (now.disks) {
        snapshot.disks = *now.disks;
    }
    update_processes(snapshot, before, now, units);
}

} // namespace lunebar::services::system
