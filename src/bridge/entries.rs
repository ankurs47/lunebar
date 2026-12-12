// Text entries in dropdowns (dropdowns.md, "Keyboard"). A bar's layer surface stays at keyboard
// mode `none`, so a click on it leaves keyboard focus with the app. While an entry shows in a
// dropdown, the bar asks for keys (`on-demand`) and the entry takes focus; once no entry in that
// dropdown shows, the bar goes back to `none` and the compositor hands focus back to the app
// (spike #5). Only where `entry_keys` holds: elsewhere switching gives the entry no keys, or
// leaves focus on the bar.
use gtk::prelude::*;
use gtk4_layer_shell::{KeyboardMode, LayerShell};

/// A GtkEntry; with `takes_keys`, one that asks for keys while it shows in a dropdown.
pub(super) fn entry(takes_keys: bool) -> gtk::Entry {
    let entry = gtk::Entry::new();
    if takes_keys {
        entry.connect_map(ask_for_keys);
        entry.connect_unmap(release_keys);
    }
    entry
}

fn ask_for_keys(entry: &gtk::Entry) {
    let Some((_, window)) = dropdown_of(entry) else { return };
    window.set_keyboard_mode(KeyboardMode::OnDemand);
    entry.grab_focus();
}

// Unmapped as its dropdown closes, or as it's hidden in one that stays open (another page).
fn release_keys(entry: &gtk::Entry) {
    let Some((popover, window)) = dropdown_of(entry) else { return };
    if !shows_another_entry(popover.upcast_ref(), entry) {
        window.set_keyboard_mode(KeyboardMode::None);
    }
}

/// The popover `entry` is in and the layer-shell window it hangs from; None outside a dropdown.
fn dropdown_of(entry: &gtk::Entry) -> Option<(gtk::Popover, gtk::Window)> {
    let popover = entry.ancestor(gtk::Popover::static_type())?.downcast::<gtk::Popover>().ok()?;
    let window = popover.parent()?.root()?.downcast::<gtk::Window>().ok()?;
    window.is_layer_window().then_some((popover, window))
}

/// Whether a mapped entry other than `entry` is under `widget`.
fn shows_another_entry(widget: &gtk::Widget, entry: &gtk::Entry) -> bool {
    let mut child = widget.first_child();
    while let Some(c) = child {
        let other = c.is::<gtk::Entry>() && &c != entry.upcast_ref::<gtk::Widget>();
        if (other && c.is_mapped()) || shows_another_entry(&c, entry) {
            return true;
        }
        child = c.next_sibling();
    }
    false
}

/// A layer-shell window's keyboard mode by the name `keyboard_mode()` gives tests.
pub(super) fn mode_name(window: &gtk::Window) -> &'static str {
    match window.keyboard_mode() {
        KeyboardMode::None => "none",
        KeyboardMode::OnDemand => "on_demand",
        KeyboardMode::Exclusive => "exclusive",
        _ => "other",
    }
}
