// Backlight writes through logind's `Session.SetBrightness`, which lets the session's user set a
// backlight without write access to sysfs.
use gtk::gio;
use gtk::glib::variant::ToVariant;

use crate::dbus;

pub(super) async fn set_brightness(name: &str, raw: u32) -> Result<(), String> {
    let bus = gio::bus_get_future(gio::BusType::System).await.map_err(|e| dbus::readable(&e))?;
    let reply = bus.call_future(
        Some("org.freedesktop.login1"),
        "/org/freedesktop/login1/session/auto",
        "org.freedesktop.login1.Session",
        "SetBrightness",
        Some(&("backlight", name, raw).to_variant()),
        None,
        gio::DBusCallFlags::NO_AUTO_START,
        dbus::TIMEOUT_MS,
    );
    reply.await.map(drop).map_err(|e| dbus::readable(&e))
}
