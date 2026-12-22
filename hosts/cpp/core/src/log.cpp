#include "lunebar/core/log.hpp"

#include <atomic>
#include <cstdio>
#include <format>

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

} // namespace

LogLevel set_log_level(LogLevel level) noexcept {
    return g_min_level.exchange(level, std::memory_order_acq_rel);
}

LogLevel log_level() noexcept {
    return g_min_level.load(std::memory_order_acquire);
}

bool log_enabled(LogLevel level) noexcept {
    const auto min_lvl = g_min_level.load(std::memory_order_relaxed);
    return level != LogLevel::Off &&
           static_cast<std::uint8_t>(level) >= static_cast<std::uint8_t>(min_lvl);
}

LogSink set_log_sink(LogSink sink) noexcept {
    return g_sink.exchange(sink != nullptr ? sink : &default_stderr_sink,
                           std::memory_order_acq_rel);
}

void log_message(LogLevel level, std::string_view target, std::string_view message) noexcept {
    if (!log_enabled(level)) {
        return;
    }
    g_sink.load(std::memory_order_acquire)(level, target, message);
}

} // namespace lunebar::core
