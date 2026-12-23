#pragma once

#include "lunebar/core/apps.hpp"
#include "lunebar/core/icons.hpp"

#include <gtkmm/image.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace lunebar::ui {

/// Adds the embedded icons to the default display's icon theme, once per process. They sit at the
/// resource prefix's root, not in a size folder, so GTK treats them as unthemed fallbacks: a theme
/// cannot shadow them, and their `lunebar-` names collide with nothing. Throws `HostError::failed`
/// when GTK has no display.
void register_icons();

/// Empties the image.
void show_nothing(Gtk::Image& image);

/// The theme icon `name`, unless the config's `icons/` folder has a file by that name.
void show_theme(Gtk::Image& image, std::string_view name, core::IconOverrides& overrides);

/// The icon in the file at `path`.
void show_file(Gtk::Image& image, const std::filesystem::path& path);

/// The character `codepoint` from the Nerd Font family, as a symbolic icon. Throws
/// `HostError::invalid` for a number that is not a codepoint.
void show_glyph(Gtk::Image& image, std::int64_t codepoint);

/// The icon of `entry` (nothing: no such app), else an icon named after `app_id`, else the generic
/// app icon. A path the entry names may be gone (an uninstalled Flatpak); then it is as if it had
/// none.
void show_app(Gtk::Image& image, const std::optional<core::AppEntry>& entry,
              std::string_view app_id, core::IconOverrides& overrides);

/// Whether the Nerd Font family has `codepoint`; false before GTK has a display.
[[nodiscard]] bool glyph_covers(std::uint32_t codepoint);

} // namespace lunebar::ui
