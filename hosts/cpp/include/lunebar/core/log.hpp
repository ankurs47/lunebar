#pragma once

#include <cstdint>
#include <format>
#include <string_view>
#include <utility>

namespace lunebar::core {

enum class LogLevel : std::uint8_t {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
    Off = 4,
};

[[nodiscard]] constexpr std::string_view log_level_name(LogLevel level) noexcept {
    switch (level) {
    case LogLevel::Debug:
        return "DEBUG";
    case LogLevel::Info:
        return "INFO";
    case LogLevel::Warn:
        return "WARN";
    case LogLevel::Error:
        return "ERROR";
    case LogLevel::Off:
        return "OFF";
    }
    std::unreachable();
}

using LogSink = void (*)(LogLevel level, std::string_view target,
                         std::string_view message) noexcept;

/// Sets the global minimum log level; returns the previous level.
LogLevel set_log_level(LogLevel level) noexcept;
[[nodiscard]] LogLevel log_level() noexcept;
[[nodiscard]] bool log_enabled(LogLevel level) noexcept;

/// Installs a custom log sink (`nullptr` restores the default stderr sink); returns the previous
/// sink.
LogSink set_log_sink(LogSink sink) noexcept;

void log_message(LogLevel level, std::string_view target, std::string_view message) noexcept;

template <typename... Args>
void log(LogLevel level, std::string_view target, std::format_string<Args...> fmt,
         Args&&... args) noexcept {
    if (!log_enabled(level)) {
        return;
    }
    try {
        auto text = std::format(fmt, std::forward<Args>(args)...);
        log_message(level, target, text);
    } catch (...) {
        log_message(level, target, "<log format error>");
    }
}

template <typename... Args>
void log_debug(std::string_view target, std::format_string<Args...> fmt, Args&&... args) noexcept {
    log(LogLevel::Debug, target, fmt, std::forward<Args>(args)...);
}

template <typename... Args>
void log_info(std::string_view target, std::format_string<Args...> fmt, Args&&... args) noexcept {
    log(LogLevel::Info, target, fmt, std::forward<Args>(args)...);
}

template <typename... Args>
void log_warn(std::string_view target, std::format_string<Args...> fmt, Args&&... args) noexcept {
    log(LogLevel::Warn, target, fmt, std::forward<Args>(args)...);
}

template <typename... Args>
void log_error(std::string_view target, std::format_string<Args...> fmt, Args&&... args) noexcept {
    log(LogLevel::Error, target, fmt, std::forward<Args>(args)...);
}

} // namespace lunebar::core
