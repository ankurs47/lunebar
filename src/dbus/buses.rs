// The buses `bar.dbus` reaches: the user's system and session buses, or, under `lunebar --test`,
// one private bus standing in for both.
use std::cell::RefCell;
use std::fmt;
use std::time::Duration;

use gtk::{gio, glib};

const CONNECT_TIMEOUT: Duration = Duration::from_secs(5);

/// A bus name that is neither `"system"` nor `"session"`.
#[derive(Debug, PartialEq)]
pub struct UnknownBus(pub String);

impl fmt::Display for UnknownBus {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "no bus named {}", self.0)
    }
}

/// The bus connections, real or the one private bus.
#[derive(Default)]
pub struct Buses {
    private: RefCell<Option<gio::DBusConnection>>,
}

impl Buses {
    /// Sends both buses' traffic to `connection` from now on.
    pub fn use_private(&self, connection: gio::DBusConnection) {
        self.private.replace(Some(connection));
    }

    /// `"system"` or `"session"`, connected within 5 s and until `cancel`.
    pub fn connection(
        &self,
        bus: &str,
        cancel: &gio::Cancellable,
    ) -> Result<impl Future<Output = Result<gio::DBusConnection, glib::Error>> + use<>, UnknownBus>
    {
        let kind = match bus {
            "system" => gio::BusType::System,
            "session" => gio::BusType::Session,
            _ => return Err(UnknownBus(bus.to_owned())),
        };
        let (private, bus, cancel) =
            (self.private.borrow().clone(), bus.to_owned(), cancel.clone());
        Ok(async move {
            if let Some(connection) = private {
                return Ok(connection);
            }
            let connecting = gio::bus_get_future(kind);
            crate::io::within(CONNECT_TIMEOUT, &cancel, connecting, || {
                format!("no answer from the {bus} bus")
            })
            .await
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use gtk::gio::prelude::*;

    #[test]
    fn only_the_system_and_session_buses_exist() {
        let buses = Buses::default();
        let unknown = buses.connection("other", &gio::Cancellable::new()).err();
        assert_eq!(unknown, Some(UnknownBus("other".into())));
        assert_eq!(unknown.unwrap().to_string(), "no bus named other");
    }

    #[test]
    fn a_cancelled_owner_ends_the_connecting() {
        crate::testing::on_main_context(|| {
            let cancel = gio::Cancellable::new();
            cancel.cancel();
            let connecting = Buses::default().connection("session", &cancel).unwrap();
            let result = glib::MainContext::default().block_on(connecting);
            assert!(result.is_err_and(|e| e.matches(gio::IOErrorEnum::Cancelled)));
        });
    }
}
