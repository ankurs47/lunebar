#pragma once

#include <gtk/gtk.h>

namespace lunebar::ui {

/// A new GtkEntry (floating); with `takes_keys`, one that asks its bar's layer surface for the
/// keyboard while it shows in a dropdown, and gives it back when no entry in that dropdown shows.
[[nodiscard]] GtkWidget* make_entry(bool takes_keys);

} // namespace lunebar::ui
