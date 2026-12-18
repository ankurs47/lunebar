// The buses `bar.dbus` reaches: the user's system and session buses, or, under `lunebar --test`,
// one private bus standing in for both.
use std::cell::RefCell;
use std::fmt;

use gtk::{gio, glib};

use super::Bus;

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
        Ok(self.bus(bus)?.connect_until(cancel))
    }

    fn bus(&self, name: &str) -> Result<Bus, UnknownBus> {
        if !matches!(name, "system" | "session") {
            return Err(UnknownBus(name.to_owned()));
        }
        Ok(match (self.private.borrow().clone(), name) {
            (Some(connection), _) => Bus::Given(connection),
            (None, "system") => Bus::System,
            (None, _) => Bus::Session,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_the_system_and_session_buses_exist() {
        let buses = Buses::default();
        let unknown = buses.connection("other", &gio::Cancellable::new()).err();
        assert_eq!(unknown, Some(UnknownBus("other".into())));
        assert_eq!(unknown.unwrap().to_string(), "no bus named other");
    }

    #[test]
    fn the_private_bus_stands_in_for_both() {
        crate::testing::on_main_context(|| {
            let Some(bus) = crate::fakes::bus::PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let (buses, private) = (Buses::default(), crate::testing::connect(&bus));
            buses.use_private(private.clone());
            for name in ["system", "session"] {
                let connecting = buses.connection(name, &gio::Cancellable::new()).unwrap();
                let connected = glib::MainContext::default().block_on(connecting);
                assert_eq!(connected.ok().as_ref(), Some(&private), "{name}");
            }
        });
    }
}
