// GLib's errors as the host's: a cancelled operation is `cancelled`, the rest `failed`. Here, not
// in the engine, whose errors keep GLib out.
use gtk::glib;

use crate::value::HostError;

impl From<glib::Error> for HostError {
    fn from(e: glib::Error) -> Self {
        if e.matches(gtk::gio::IOErrorEnum::Cancelled) {
            return HostError::cancelled();
        }
        HostError::failed(e.message())
    }
}

impl From<crate::platform::dbus::UnknownBus> for HostError {
    fn from(e: crate::platform::dbus::UnknownBus) -> Self {
        HostError::invalid(e.to_string())
    }
}
