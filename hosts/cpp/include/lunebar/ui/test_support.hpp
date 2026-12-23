#pragma once

#include "lunebar/contract/value.hpp"

#include <glibmm/refptr.h>
#include <gtkmm/image.h>
#include <gtkmm/picture.h>
#include <gtkmm/widget.h>
#include <gtkmm/window.h>

#include <cstdint>
#include <optional>
#include <string_view>

namespace lunebar::ui {

/// What the JS tests look at that a running bar has no use for (`lunebar --test`).

/// A layer-shell window showing `child`, anchored to the top; `width` and `height` size it, and
/// come together. Throws `HostError::invalid` for one without the other.
[[nodiscard]] Glib::RefPtr<Gtk::Widget> make_test_window(Gtk::Widget& child,
                                                         std::optional<std::uint32_t> width,
                                                         std::optional<std::uint32_t> height);

/// The narrowest `widget` can be.
[[nodiscard]] std::int64_t minimum_width(Gtk::Widget& widget);

/// The keyboard mode of the layer window that shows `widget` (a dropdown's popover is shown by its
/// parent's window); null when it is in none.
[[nodiscard]] contract::Value window_keyboard_mode(Gtk::Widget& widget);

/// `{ kind, value }` for what `image` shows: `icon_name` with the name, `file` with the path,
/// `glyph` with the paintable's type, or `empty`.
[[nodiscard]] contract::Value icon_shown(Gtk::Image& image);

/// The intrinsic width of what `picture` shows; null when it shows nothing.
[[nodiscard]] contract::Value picture_shown(Gtk::Picture& picture);

/// Whether the icon theme of the default display has `name`. Throws `HostError::failed` without a
/// display.
[[nodiscard]] bool icon_theme_has(std::string_view name);

} // namespace lunebar::ui
