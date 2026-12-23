#pragma once

#include "lunebar/contract/value.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

typedef struct _GtkWidget GtkWidget;

namespace Gtk {
class Widget;
}

namespace lunebar::ui {

/// The gtkmm wrapper of a widget. Throws `HostError::failed` when gtkmm was never initialized
/// (`Glib::wrap` gives null then), so every caller reports that one cause the same way.
[[nodiscard]] Gtk::Widget& wrapped(GtkWidget* widget);

// The `ui` functions that take a widget find its gtkmm wrapper, so gtkmm has to be set up first:
// `Gtk::Application`'s startup does it, and so does `Gtk::init_gtkmm_internals()` after
// `gtk_init`. Without it a widget is not recognized as a `Gtk::Image`, a `Gtk::Button`, etc.

/// A new widget of the primitive JS calls `type` (`box`, `label`, ...), with one reference that
/// the caller owns. Throws `HostError::invalid` for an unknown type and `HostError::failed` when
/// GTK has no display.
[[nodiscard]] GtkWidget* make_widget(std::string_view type);

/// Puts `child` right after `after` (first when null) in `parent`, whether or not it is a child
/// yet: a box's or a flow box's children in order, an overlay's on top of its base. A popover goes
/// on any widget, as its anchor. Throws `HostError::invalid` for a parent that takes no children.
void place(GtkWidget* parent, GtkWidget* child, GtkWidget* after);

/// Takes `child` out of whatever holds it, through that container's own API.
void unparent(GtkWidget* child);

/// What a widget built by JS is released as: out of its parent, or destroyed when a window.
void release(GtkWidget* widget);

/// The handle JS holds `widget` under, if it made it.
using WidgetId = std::function<std::optional<std::uint32_t>(GtkWidget*)>;

/// `{ id, type, sensitive, classes, visible, text, ellipsized, tooltip, xalign, cell, hexpand,
/// checked, children }` for `widget` and everything under it, for tests to look at.
[[nodiscard]] contract::Value inspect(GtkWidget* widget, const WidgetId& id_of);

} // namespace lunebar::ui
