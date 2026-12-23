#include "lunebar/core/log_filter.hpp"

#include <algorithm>
#include <format>
#include <ranges>

namespace lunebar::core {

namespace {

std::string_view trimmed(std::string_view text) {
    const auto blank = [](char c) { return c == ' ' || c == '\t'; };
    while (!text.empty() && blank(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && blank(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

std::expected<LogLevel, std::string> level_named(std::string_view name) {
    if (name == "debug") {
        return LogLevel::Debug;
    }
    if (name == "info") {
        return LogLevel::Info;
    }
    if (name == "warn") {
        return LogLevel::Warn;
    }
    if (name == "error") {
        return LogLevel::Error;
    }
    return std::unexpected(std::format("'{}' isn't a log level: debug, info, warn or error", name));
}

} // namespace

std::expected<LogFilter, std::string> LogFilter::parse(std::string_view spec) {
    if (trimmed(spec).empty()) {
        return std::unexpected("an empty log level: give debug, info, warn or error");
    }
    LogFilter filter;
    for (const auto part_range : spec | std::views::split(',')) {
        const auto part = trimmed(std::string_view(part_range));
        const auto equals = part.find('=');
        const auto name =
            trimmed(equals == std::string_view::npos ? part : part.substr(equals + 1));
        const auto level = level_named(name);
        if (!level) {
            return std::unexpected(level.error());
        }
        if (equals == std::string_view::npos) {
            filter.threshold_ = *level;
            continue;
        }
        const auto source = trimmed(part.substr(0, equals));
        if (source.empty()) {
            return std::unexpected(std::format("'{}': a source before the '='", part));
        }
        filter.sources_.emplace_back(std::string(source), *level);
    }
    return filter;
}

bool LogFilter::shows(LogLevel level, std::string_view target) const noexcept {
    const auto found = std::ranges::find(sources_ | std::views::reverse, target,
                                         &std::pair<std::string, LogLevel>::first);
    const auto wanted = found == sources_.rend() ? threshold_ : found->second;
    return level != LogLevel::Off && std::to_underlying(level) >= std::to_underlying(wanted);
}

LogLevel LogFilter::lowest() const noexcept {
    auto lowest = threshold_;
    for (const auto& source : sources_) {
        lowest = std::min(lowest, source.second);
    }
    return lowest;
}

} // namespace lunebar::core
