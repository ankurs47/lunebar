// Icons (icons.md): the embedded set, compiled into a GResource and added to GTK's icon theme; the
// config's icons/ folder, which overrides any icon by file name; Nerd Font glyphs; app lookup.
pub mod apps;
pub mod glyph;
mod overrides;

use std::sync::Once;

use gtk::gio;

pub use overrides::Overrides;

/// The embedded fallback for an app with no icon of its own.
pub const APP_GENERIC: &str = "lunebar-app_generic-symbolic";

/// Adds the embedded icons to the display's icon theme, once per process.
pub fn register(display: &gtk::gdk::Display) {
    static REGISTER: Once = Once::new();
    REGISTER.call_once(|| {
        if let Err(e) = gio::resources_register_include!("icons.gresource") {
            log::warn!("can't load the embedded icons: {e}");
        }
    });
    let theme = gtk::IconTheme::for_display(display);
    let prefix = env!("LUNEBAR_ICON_PREFIX");
    if !theme.resource_path().iter().any(|p| p == prefix) {
        theme.add_resource_path(prefix);
    }
}
