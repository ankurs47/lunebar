#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace lunebar::core {

/// The embedded fallback for an app with no icon of its own.
inline constexpr std::string_view kAppGenericIcon = "lunebar-app_generic-symbolic";

/// The config's `icons/` folder: a file there named after an icon replaces it, ahead of the
/// embedded set and the icon theme (`lunebar-cpu-symbolic.svg` for `bar.icon.cpu`, `firefox.svg`
/// for the theme's `firefox`). Each name is looked up once, so a reload sees new files.
class IconOverrides {
public:
    explicit IconOverrides(std::filesystem::path dir) : dir_(std::move(dir)) {}

    /// The file replacing the icon `name`, if the folder has one. Never a name with a `/`.
    [[nodiscard]] std::optional<std::filesystem::path> file(std::string_view name);

private:
    std::filesystem::path dir_;
    std::map<std::string, std::optional<std::filesystem::path>, std::less<>> found_;
};

/// The best Nerd Font family of `names`: Symbols Nerd Font, else a monospaced one (its icons are
/// one width), else any; nothing when there is none.
[[nodiscard]] std::optional<std::string> pick_nerd_family(std::span<const std::string> names);

/// The font size, in pixels, that makes a glyph whose ink is `ink_side` at `side` pixels fill
/// 85% of a `side` box (as a symbolic icon does), within half to one and a half of `side`, so a
/// small mark (a dot, a dash) stays small.
[[nodiscard]] double fitted_glyph_size(double side, double ink_side) noexcept;

} // namespace lunebar::core
