// The buses `bar.dbus` reaches: the user's system and session buses, or, under `lunebar --test`,
// one private bus standing in for both.
use std::cell::RefCell;
use std::time::Duration;

use gtk::{gio, glib};

use crate::engine::HostError;

const CONNECT_TIMEOUT: Duration = Duration::from_secs(5);

#[derive(Default)]
pub struct Buses {
    private: RefCell<Option<gio::DBusConnection>>,
}

impl Buses {
    /// Sends both buses' traffic to `connection` from now on.
    pub fn use_private(&self, connection: gio::DBusConnection) {
        self.private.replace(Some(connection));
    }

    /// `"system"` or `"session"`.
    pub fn connection(
        &self,
        bus: &str,
    ) -> Result<impl Future<Output = Result<gio::DBusConnection, HostError>> + use<>, HostError>
    {
        let kind = match bus {
            "system" => gio::BusType::System,
            "session" => gio::BusType::Session,
            _ => return Err(HostError::invalid(format!("no bus named {bus}"))),
        };
        let (private, bus) = (self.private.borrow().clone(), bus.to_owned());
        Ok(async move {
            if let Some(connection) = private {
                return Ok(connection);
            }
            let connecting = gio::bus_get_future(kind);
            glib::future_with_timeout(CONNECT_TIMEOUT, connecting)
                .await
                .map_err(|_| HostError::failed(format!("no answer from the {bus} bus")))?
                .map_err(HostError::from)
        })
    }
}
