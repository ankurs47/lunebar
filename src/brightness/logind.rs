// Backlight writes through logind's `Session.SetBrightness`, which lets the session's user set a
// backlight without write access to sysfs.
use gtk::glib::variant::ToVariant;

use crate::dbus::{self, Bus, Object};

const SESSION: Object<'static> = Object {
    name: "org.freedesktop.login1",
    path: "/org/freedesktop/login1/session/auto",
    iface: "org.freedesktop.login1.Session",
};

pub(super) async fn set_brightness(bus: &Bus, name: &str, raw: u32) -> Result<(), String> {
    let connection = bus.connect().await.map_err(|e| dbus::readable(&e))?;
    let args = ("backlight", name, raw).to_variant();
    let reply = dbus::call(&connection, SESSION, "SetBrightness", Some(&args)).await;
    reply.map(drop).map_err(|e| dbus::readable(&e))
}
