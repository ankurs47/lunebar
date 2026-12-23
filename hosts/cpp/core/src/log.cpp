#include "lunebar/core/log.hpp"

#include "lunebar/core/log_filter.hpp"

#include <atomic>
#include <cstdio>
#include <format>
#include <memory>
#include <utility>

namespace lunebar::core {

namespace {

void default_stderr_sink(LogLevel level, std::string_view target,
                         std::string_view message) noexcept {
    try {
        auto line = target.empty()
                        ? std::format("[{}] {}\n", log_level_name(level), message)
                        : std::format("[{}] {}: {}\n", log_level_name(level), target, message);
        std::fputs(line.c_str(), stderr);
    } catch (...) {
        std::fputs("[ERROR] log sink failed\n", stderr);
    }
}

std::atomic<LogLevel> g_min_level{LogLevel::Info};
std::atomic<LogSink> g_sink{&default_stderr_sink};
// What `--log-level` asked for, none until then: `g_min_level` alone decides.
std::atomic<std::shared_ptr<const LogFilter>> g_filter;

} // namespace

LogLevel set_log_level(LogLevel level) noexcept {
    g_filter.store(nullptr);
    return g_min_level.exchange(level, std::memory_order_acq_rel);
}

void set_log_filter(LogFilter filter) {
    const auto lowest = filter.lowest();
    g_filter.store(std::make_shared<const LogFilter>(std::move(filter)));
    g_min_level.store(lowest, std::memory_order_release);
}

LogLevel log_level() noexcept {
    return g_min_level.load(std::memory_order_acquire);
}

bool log_enabled(LogLevel level) noexcept {
    const auto min_lvl = g_min_level.load(std::memory_order_relaxed);
    return level != LogLevel::Off && std::to_underlying(level) >= std::to_underlying(min_lvl);
}

LogSink set_log_sink(LogSink sink) noexcept {
    return g_sink.exchange(sink != nullptr ? sink : &default_stderr_sink,
                           std::memory_order_acq_rel);
}

void log_message(LogLevel level, std::string_view target, std::string_view message) noexcept {
    if (!log_enabled(level)) {
        return;
    }
    if (const auto filter = g_filter.load(); filter && !filter->shows(level, target)) {
        return;
    }
    g_sink.load(std::memory_order_acquire)(level, target, message);
}

} // namespace lunebar::core
