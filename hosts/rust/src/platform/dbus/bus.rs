// Which bus a backend talks on: the user's system or session bus, or a connection it was given (a
// test's private bus, `lunebar --test`'s). Every connecting goes through `connect`, which bounds
// the wait.
use gtk::{gio, glib};

use super::TIMEOUT;

#[derive(Clone, Debug)]
pub enum Bus {
    System,
    Session,
    Given(gio::DBusConnection),
}

impl Bus {
    /// The connection, within 5 s.
    pub fn connect(
        &self,
    ) -> impl Future<Output = Result<gio::DBusConnection, glib::Error>> + use<> {
        self.connect_until(&gio::Cancellable::new())
    }

    /// The connection, within 5 s and until `cancel`. GIO shares one connection per bus.
    pub fn connect_until(
        &self,
        cancel: &gio::Cancellable,
    ) -> impl Future<Output = Result<gio::DBusConnection, glib::Error>> + use<> {
        let (bus, cancel) = (self.clone(), cancel.clone());
        async move {
            let (kind, name) = match bus {
                Self::System => (gio::BusType::System, "system"),
                Self::Session => (gio::BusType::Session, "session"),
                Self::Given(connection) => return Ok(connection),
            };
            let connecting = gio::bus_get_future(kind);
            crate::platform::io::within(TIMEOUT, &cancel, connecting, || {
                format!("no answer from the {name} bus")
            })
            .await
        }
    }
}

#[cfg(test)]
mod tests {
    use gtk::gio::prelude::*;

    use super::*;
    use crate::fakes::bus::PrivateBus;
    use crate::testing::{connect, on_main_context};

    #[test]
    fn a_given_connection_is_used_as_it_is() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let given = connect(&bus);
            let connected =
                glib::MainContext::default().block_on(Bus::Given(given.clone()).connect());
            assert_eq!(connected.ok(), Some(given));
        });
    }

    #[test]
    fn a_cancelled_owner_ends_the_connecting() {
        on_main_context(|| {
            let cancel = gio::Cancellable::new();
            cancel.cancel();
            let connecting = Bus::Session.connect_until(&cancel);
            let result = glib::MainContext::default().block_on(connecting);
            assert!(result.is_err_and(|e| e.matches(gio::IOErrorEnum::Cancelled)));
        });
    }
}
