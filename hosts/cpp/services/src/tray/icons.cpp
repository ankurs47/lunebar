#include "lunebar/services/tray/icons.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/platform/png.hpp"

#include <glibmm/miscutils.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <format>
#include <fstream>
#include <ranges>
#include <system_error>

namespace lunebar::services::tray {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view kTarget = "tray";
constexpr std::uint32_t kWanted = 48;
// How deep an app's icon folder is searched (`hicolor/48x48/apps/name.png`).
constexpr int kSearchDepth = 4;

// `name.png`, `.svg` or `.xpm` (or `name` itself when it has an extension) under `dir`.
std::optional<fs::path> find_icon_file(const fs::path& dir, const std::string& name, int depth) {
    const std::array names = {name, name + ".png", name + ".svg", name + ".xpm"};
    std::error_code ignored;
    for (const auto& candidate : names) {
        if (fs::is_regular_file(dir / candidate, ignored)) {
            return dir / candidate;
        }
    }
    if (depth >= kSearchDepth) {
        return std::nullopt;
    }
    std::vector<fs::path> dirs;
    for (const auto& entry : fs::directory_iterator(dir, ignored)) {
        if (entry.is_directory(ignored)) {
            dirs.push_back(entry.path());
        }
    }
    // Bigger sizes sort later by name ("16x16" < "48x48"), and `scalable` last: prefer those.
    std::ranges::sort(dirs);
    for (const auto& sub : dirs | std::views::reverse) {
        if (auto found = find_icon_file(sub, name, depth + 1)) {
            return found;
        }
    }
    return std::nullopt;
}

std::uint64_t content_hash(std::string_view data, std::uint32_t width) {
    return std::hash<std::string_view>{}(data) ^ (std::uint64_t{width} * 0x9E3779B97F4A7C15ULL);
}

// Written beside it under a name of its own, then renamed into place: two bars may write the same
// icon at once, and a half-written file must never pass for a cached one.
std::optional<std::string> write_file(const fs::path& file, std::string_view data) {
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    auto temporary = file;
    temporary +=
        std::format(".{}.tmp", std::chrono::steady_clock::now().time_since_epoch().count());
    if (!error) {
        std::ofstream out(temporary, std::ios::binary);
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!out.good()) {
            error = std::make_error_code(std::errc::io_error);
        }
    }
    if (!error) {
        fs::rename(temporary, file, error);
    }
    if (error) {
        core::log_warn(kTarget, "can't write the icon {}: {}", file.string(), error.message());
        fs::remove(temporary, error);
        return std::nullopt;
    }
    return file.string();
}

std::optional<std::string> write_png(const Pixmap& pixmap, const fs::path& folder) {
    const auto png = platform::encode_png(pixmap.width, pixmap.height, pixmap.argb);
    if (png.empty()) {
        return std::nullopt;
    }
    const auto file = folder / std::format("{:016x}.png", content_hash(png, pixmap.width));
    std::error_code ignored;
    if (fs::is_regular_file(file, ignored)) {
        return file.string();
    }
    return write_file(file, png);
}

} // namespace

fs::path icon_root() {
    return fs::path(Glib::get_user_runtime_dir()) / "lunebar" / "tray";
}

fs::path folder_of(const fs::path& root, unsigned pid) {
    return root / std::to_string(pid);
}

const Pixmap* best_pixmap(std::span<const Pixmap> pixmaps) {
    const Pixmap* big_enough = nullptr;
    const Pixmap* widest = nullptr;
    for (const auto& pixmap : pixmaps) {
        if (pixmap.width >= kWanted &&
            (big_enough == nullptr || pixmap.width < big_enough->width)) {
            big_enough = &pixmap;
        }
        if (widest == nullptr || pixmap.width > widest->width) {
            widest = &pixmap;
        }
    }
    return big_enough != nullptr ? big_enough : widest;
}

std::optional<std::string> resolve_icon(const IconSource& source, bool in_theme,
                                        const fs::path& folder) {
    if (source.name) {
        if (source.name->starts_with('/')) {
            return source.name;
        }
        if (source.theme_path) {
            if (auto own = find_icon_file(*source.theme_path, *source.name, 0)) {
                return own->string();
            }
        }
        if (in_theme || source.pixmaps.empty()) {
            return source.name;
        }
    }
    const auto* const best = best_pixmap(source.pixmaps);
    return best != nullptr ? write_png(*best, folder) : std::nullopt;
}

std::optional<std::string> write_png_data(std::string_view data, const fs::path& folder) {
    const auto file = folder / std::format("{:016x}.png", content_hash(data, 0));
    std::error_code ignored;
    if (fs::is_regular_file(file, ignored)) {
        return file.string();
    }
    return write_file(file, data);
}

void clear_stale_icons(const fs::path& root, const std::function<bool(unsigned)>& running) {
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(root, error)) {
        const auto name = entry.path().filename().string();
        unsigned pid = 0;
        const auto [end, parsed] = std::from_chars(name.data(), name.data() + name.size(), pid);
        if (parsed != std::errc{} || end != name.data() + name.size() ||
            !entry.is_directory(error) || running(pid)) {
            continue;
        }
        fs::remove_all(entry.path(), error);
        if (error) {
            core::log_debug(kTarget, "can't remove {}: {}", entry.path().string(), error.message());
        }
    }
}

bool process_runs(unsigned pid) {
    std::error_code ignored;
    return fs::exists(fs::path("/proc") / std::to_string(pid), ignored);
}

} // namespace lunebar::services::tray
