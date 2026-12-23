#pragma once

// The commands that run one JS module and exit with its status: `--test` and `check`.

#include <filesystem>
#include <optional>
#include <string>

namespace lunebar::app {

/// Runs the test module `file` until it calls `host.exit`: its status, or 1 if it couldn't load.
/// Refuses a live display.
[[nodiscard]] int run_test(const std::filesystem::path& file,
                           const std::optional<std::string>& user_gtk_theme);

/// Loads the config in `dir` without a bar and reports what is wrong with it: the exit status.
[[nodiscard]] int run_check(const std::filesystem::path& dir,
                            const std::optional<std::string>& user_gtk_theme);

} // namespace lunebar::app
