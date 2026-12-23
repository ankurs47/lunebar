#pragma once

#include "lunebar/core/log.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::core {

/// What `--log-level` asks for: a level for everything (`info`) and levels for single sources,
/// which are the log targets (`info,network=debug`). The last of the same source wins.
class LogFilter {
public:
    /// `debug`, `info`, `warn` or `error`, alone or with `source=level` parts after commas.
    [[nodiscard]] static std::expected<LogFilter, std::string> parse(std::string_view spec);

    [[nodiscard]] bool shows(LogLevel level, std::string_view target) const noexcept;
    /// The most a message can be shown at: where the cheap check before formatting stops.
    [[nodiscard]] LogLevel lowest() const noexcept;

private:
    LogLevel threshold_ = LogLevel::Info;
    std::vector<std::pair<std::string, LogLevel>> sources_;
};

/// Applies `filter` to every message from now on (`set_log_level` is the filter without sources).
void set_log_filter(LogFilter filter);

} // namespace lunebar::core
