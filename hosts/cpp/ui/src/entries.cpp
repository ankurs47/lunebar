#include "entries.hpp"

#include "lunebar/ui/widgets.hpp"

#include <gtk4-layer-shell.h>

#include <optional>
#include <string_view>

// Text entries in dropdowns (`docs/design/dropdowns.md`, "Keyboard"). A bar's layer surface stays
// at keyboard mode `none`, so a click on it leaves keyboard focus with the app. While an entry
// shows in a dropdown, the bar asks for keys (`on-demand`) and the entry takes focus; once no entry
// in that dropdown shows, the bar goes back to `none` and the compositor hands focus back to the
// app. Only where the compositor's `entry_keys` capability holds: elsewhere switching gives the
// entry no keys, or leaves focus on the bar.
namespace lunebar::ui {

namespace {

struct Dropdown {
    GtkWidget* popover;
    GtkWindow* window;
};

// The popover `entry` is in and the layer-shell window it hangs from; none outside a dropdown.
std::optional<Dropdown> dropdown_of(GtkWidget* entry) {
    GtkWidget* const popover = gtk_widget_get_ancestor(entry, GTK_TYPE_POPOVER);
    GtkWidget* const parent = popover != nullptr ? gtk_widget_get_parent(popover) : nullptr;
    GtkRoot* const root = parent != nullptr ? gtk_widget_get_root(parent) : nullptr;
    if (root == nullptr || !GTK_IS_WINDOW(root) ||
        gtk_layer_is_layer_window(GTK_WINDOW(root)) == FALSE) {
        return std::nullopt;
    }
    return Dropdown{popover, GTK_WINDOW(root)};
}

// Whether a mapped entry other than `entry` is under `widget`.
bool shows_another_entry(GtkWidget* widget, GtkWidget* entry) {
    for (auto* child = gtk_widget_get_first_child(widget); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        const bool other = GTK_IS_ENTRY(child) && child != entry;
        if ((other && gtk_widget_get_mapped(child) != FALSE) || shows_another_entry(child, entry)) {
            return true;
        }
    }
    return false;
}

void ask_for_keys(GtkWidget* entry, gpointer /*data*/) {
    if (const auto dropdown = dropdown_of(entry)) {
        gtk_layer_set_keyboard_mode(dropdown->window, GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
        gtk_widget_grab_focus(entry);
    }
}

// Unmapped as its dropdown closes, or as it is hidden in one that stays open (another page).
void release_keys(GtkWidget* entry, gpointer /*data*/) {
    const auto dropdown = dropdown_of(entry);
    if (dropdown && !shows_another_entry(dropdown->popover, entry)) {
        gtk_layer_set_keyboard_mode(dropdown->window, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    }
}

} // namespace

GtkWidget* make_entry(bool takes_keys) {
    GtkWidget* const entry = gtk_entry_new();
    if (takes_keys) {
        g_signal_connect(entry, "map", G_CALLBACK(ask_for_keys), nullptr);
        g_signal_connect(entry, "unmap", G_CALLBACK(release_keys), nullptr);
    }
    return entry;
}

std::string_view keyboard_mode_name(Gtk::Window& window) {
    switch (gtk_layer_get_keyboard_mode(window.gobj())) {
    case GTK_LAYER_SHELL_KEYBOARD_MODE_NONE:
        return "none";
    case GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND:
        return "on_demand";
    case GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE:
        return "exclusive";
    default:
        return "other";
    }
}

} // namespace lunebar::ui
