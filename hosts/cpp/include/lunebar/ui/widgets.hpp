#pragma once

#include "lunebar/contract/value.hpp"

#include <glibmm/refptr.h>
#include <gtkmm/widget.h>
#include <gtkmm/window.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

namespace lunebar::ui {

/// A new widget of the primitive JS calls `type` (`box`, `label`, ...), with the one reference the
/// caller owns. Throws `HostError::invalid` for an unknown type and `HostError::failed` when GTK
/// has no display or gtkmm was never set up (`Gtk::Application`'s startup does it, and so does
/// `Gtk::init_gtkmm_internals()` after `gtk_init`).
/// An `entry` made with `entry_keys` (the compositor gives keys to a layer surface asked on demand)
/// asks for them while it shows in a dropdown.
[[nodiscard]] Glib::RefPtr<Gtk::Widget> make_widget(std::string_view type, bool entry_keys = false);

/// A layer-shell window's keyboard mode by name (`none`, `on_demand`, `exclusive`), for tests.
[[nodiscard]] std::string_view keyboard_mode_name(Gtk::Window& window);

/// Puts `child` right after `after` (first when null) in `parent`, whether or not it is a child
/// yet: a box's or a flow box's children in order, an overlay's on top of its base. A popover goes
/// on any widget, as its anchor. Throws `HostError::invalid` for a parent that takes no children.
void place(Gtk::Widget& parent, Gtk::Widget& child, Gtk::Widget* after);

/// Takes `child` out of whatever holds it, through that container's own API.
void unparent(Gtk::Widget& child);

/// What a widget built by JS is released as: out of its parent, or destroyed when a window.
void release(Gtk::Widget& widget);

/// The handle JS holds `widget` under, if it made it.
using WidgetId = std::move_only_function<std::optional<std::uint32_t>(Gtk::Widget&) const>;

/// `{ x, width, window_width, window_height, monitor_height }` of a mapped widget in its window,
/// as the JS layer places dropdowns by it; null for one that is not mapped.
[[nodiscard]] contract::Value geometry(Gtk::Widget& widget);

/// `{ id, type, sensitive, classes, visible, text, ellipsized, tooltip, xalign, cell, hexpand,
/// checked, children }` for `widget` and everything under it, for tests to look at.
[[nodiscard]] contract::Value inspect(Gtk::Widget& widget, const WidgetId& id_of);

} // namespace lunebar::ui
