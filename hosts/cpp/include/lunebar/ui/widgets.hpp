#pragma once

#include "lunebar/contract/value.hpp"

#include <glibmm/refptr.h>
#include <gtkmm/widget.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

typedef struct _GtkWidget GtkWidget;

namespace lunebar::ui {

// Transitional: the event functions still take the C widget.
[[nodiscard]] Gtk::Widget& wrapped(GtkWidget* widget);

/// A new widget of the primitive JS calls `type` (`box`, `label`, ...), with the one reference the
/// caller owns. Throws `HostError::invalid` for an unknown type and `HostError::failed` when GTK
/// has no display or gtkmm was never set up (`Gtk::Application`'s startup does it, and so does
/// `Gtk::init_gtkmm_internals()` after `gtk_init`).
[[nodiscard]] Glib::RefPtr<Gtk::Widget> make_widget(std::string_view type);

/// Puts `child` right after `after` (first when null) in `parent`, whether or not it is a child
/// yet: a box's or a flow box's children in order, an overlay's on top of its base. A popover goes
/// on any widget, as its anchor. Throws `HostError::invalid` for a parent that takes no children.
void place(Gtk::Widget& parent, Gtk::Widget& child, Gtk::Widget* after);

/// Takes `child` out of whatever holds it, through that container's own API.
void unparent(Gtk::Widget& child);

/// What a widget built by JS is released as: out of its parent, or destroyed when a window.
void release(Gtk::Widget& widget);

/// The handle JS holds `widget` under, if it made it.
using WidgetId = std::function<std::optional<std::uint32_t>(Gtk::Widget&)>;

/// `{ id, type, sensitive, classes, visible, text, ellipsized, tooltip, xalign, cell, hexpand,
/// checked, children }` for `widget` and everything under it, for tests to look at.
[[nodiscard]] contract::Value inspect(Gtk::Widget& widget, const WidgetId& id_of);

} // namespace lunebar::ui
