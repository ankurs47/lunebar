#pragma once

// A tray item's icon as `Item::icon` holds it: a theme name, or a file. Apps give a theme name, a
// name to look up in a folder of their own (`IconThemePath`), an absolute path, or only pixels;
// some give a theme name the theme doesn't have, with pixels beside it. Pixels are written out as
// PNG files named after their content, so an unchanged icon keeps its path.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::tray {

/// One ARGB32 image, big-endian (SNI's pixmaps).
struct Pixmap {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> argb;

    [[nodiscard]] bool operator==(const Pixmap&) const = default;
};

/// What an item says its icon is.
struct IconSource {
    std::optional<std::string> name;
    std::optional<std::string> theme_path;
    std::vector<Pixmap> pixmaps;

    [[nodiscard]] bool operator==(const IconSource&) const = default;
};

/// Where every bar's PNG files go, each bar in a folder of its own.
[[nodiscard]] std::filesystem::path icon_root();

/// This bar's folder under `root`: two bars of one user (on two seats, or a nested session) must
/// not clear each other's icons.
[[nodiscard]] std::filesystem::path folder_of(const std::filesystem::path& root, unsigned pid);

/// The icon `source` resolves to. `in_theme` says whether the theme has its name, asked on the
/// main thread beforehand. Blocking: it searches folders and writes files.
[[nodiscard]] std::optional<std::string> resolve_icon(const IconSource& source, bool in_theme,
                                                      const std::filesystem::path& folder);

/// The smallest pixmap at least 48 pixels wide (a bar icon at scale 2), else the widest.
[[nodiscard]] const Pixmap* best_pixmap(std::span<const Pixmap> pixmaps);

/// Writes PNG bytes an app sent (a menu entry's `icon-data`) as a file named after them.
[[nodiscard]] std::optional<std::string> write_png_data(std::string_view data,
                                                        const std::filesystem::path& folder);

/// Removes what bars no longer running left under `root`: their folders (named after their
/// process id). Another running bar's folder stays, since its items show those files.
void clear_stale_icons(const std::filesystem::path& root,
                       const std::function<bool(unsigned pid)>& running);

/// Whether the process `pid` runs.
[[nodiscard]] bool process_runs(unsigned pid);

} // namespace lunebar::services::tray
