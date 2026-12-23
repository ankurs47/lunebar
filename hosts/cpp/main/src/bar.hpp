#pragma once

// `lunebar` with no subcommand: the bar. The composition root of a running bar: it claims the
// display, opens the IPC socket, starts the compositor and hands the app everything it needs.

#include "lunebar/app/ipc/paths.hpp"

#include <filesystem>
#include <optional>
#include <string>

namespace lunebar::app {

struct BarSettings {
    std::filesystem::path config_dir;
    ipc::Paths paths;
    /// Quit the bar that holds the display, and take its place.
    bool replace = false;
    /// What `--log-level` was, for `lunebar msg info`.
    std::string log_level;
    /// `GTK_THEME` as the user started the bar with it.
    std::optional<std::string> user_gtk_theme;
};

/// Runs the bar until it quits: the process's exit status.
[[nodiscard]] int run_bar(BarSettings settings);

} // namespace lunebar::app
