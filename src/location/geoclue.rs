// A GeoClue client (services.md, `svc.location`): asks the manager for a client, names itself
// `lunebar` at city accuracy with a 1 km distance threshold, starts it, and reads each location `LocationUpdated` points at.
// Calls may start GeoClue by D-Bus activation, the one service that may be started.
use std::cell::Cell;
use std::collections::HashMap;
use std::rc::Rc;

use gtk::gio::prelude::*;
use gtk::glib::variant::{ObjectPath, ToVariant};
use gtk::{gio, glib};

use super::{Fix, Origin};
use crate::dbus;

const NAME: &str = "org.freedesktop.GeoClue2";
const MANAGER_PATH: &str = "/org/freedesktop/GeoClue2/Manager";
const MANAGER: &str = "org.freedesktop.GeoClue2.Manager";
const CLIENT: &str = "org.freedesktop.GeoClue2.Client";
const LOCATION: &str = "org.freedesktop.GeoClue2.Location";
/// `GCLUE_ACCURACY_LEVEL_CITY`.
const CITY: u32 = 4;
/// Metres a fix must move before GeoClue reports it, so Wi-Fi drift doesn't refetch a forecast.
const DISTANCE_THRESHOLD: u32 = 1000;

/// A client, stopped when dropped; once started, its fixes go to the callback `client` was given.
pub struct Session {
    connection: gio::DBusConnection,
    path: String,
    _updates: gio::SignalSubscription,
}

/// A client on `connection`, not yet started; `on_fix` gets each location once it is. The error
/// is GeoClue's (not installed) or the bus's.
pub async fn client(
    connection: &gio::DBusConnection,
    on_fix: impl Fn(Fix) + 'static,
) -> Result<Session, String> {
    let (path,) = call(connection, MANAGER_PATH, MANAGER, "GetClient", None)
        .await?
        .get::<(ObjectPath,)>()
        .ok_or("GetClient answered something else")?;
    let path = path.as_str().to_owned();
    set(connection, &path, "DesktopId", "lunebar".to_variant()).await?;
    set(connection, &path, "RequestedAccuracyLevel", CITY.to_variant()).await?;
    set(connection, &path, "DistanceThreshold", DISTANCE_THRESHOLD.to_variant()).await?;
    Ok(Session {
        _updates: follow(connection, &path, on_fix),
        connection: connection.clone(),
        path,
    })
}

impl Session {
    /// Starts locating; the error is GeoClue's (refused) or the bus's.
    pub async fn start(&self) -> Result<(), String> {
        call(&self.connection, &self.path, CLIENT, "Start", None).await.map(drop)
    }

    /// Stops locating, without waiting for the answer. GeoClue may still be deciding whether to
    /// allow a `Start`, and a `Stop` meanwhile doesn't cancel it: stop again once it answers.
    pub fn stop(&self) {
        let flags = gio::DBusCallFlags::NO_AUTO_START;
        let (none, cancel) = (None::<&glib::VariantTy>, gio::Cancellable::NONE);
        self.connection.call(
            Some(NAME),
            &self.path,
            CLIENT,
            "Stop",
            None,
            none,
            flags,
            dbus::TIMEOUT_MS,
            cancel,
            |result| {
                if let Err(e) = result {
                    log::debug!(target: "location", "GeoClue didn't stop: {}", dbus::readable(&e));
                }
            },
        );
    }
}

impl Drop for Session {
    fn drop(&mut self) {
        self.stop();
    }
}

// Each `LocationUpdated` names a new location object; a read that finishes after a later one
// started is dropped.
fn follow(
    connection: &gio::DBusConnection,
    path: &str,
    on_fix: impl Fn(Fix) + 'static,
) -> gio::SignalSubscription {
    let (weak, on_fix, latest) =
        (connection.downgrade(), Rc::new(on_fix), Rc::new(Cell::new(0u64)));
    connection.subscribe_to_signal(
        Some(NAME),
        Some(CLIENT),
        Some("LocationUpdated"),
        Some(path),
        None,
        gio::DBusSignalFlags::NONE,
        move |signal| {
            let Some((_, new)) = signal.parameters.get::<(ObjectPath, ObjectPath)>() else {
                return;
            };
            let Some(connection) = weak.upgrade() else { return };
            let (on_fix, latest, read) = (on_fix.clone(), latest.clone(), latest.get() + 1);
            latest.set(read);
            glib::spawn_future_local(async move {
                let fix = location(&connection, new.as_str()).await;
                match fix {
                    Ok(fix) if latest.get() == read => on_fix(fix),
                    Ok(_) => {}
                    Err(e) => log::warn!(target: "location", "GeoClue's location: {e}"),
                }
            });
        },
    )
}

async fn location(connection: &gio::DBusConnection, path: &str) -> Result<Fix, String> {
    let args = (LOCATION,).to_variant();
    let all = call(connection, path, "org.freedesktop.DBus.Properties", "GetAll", Some(&args));
    let (props,) =
        all.await?.get::<(HashMap<String, glib::Variant>,)>().ok_or("GetAll answered wrongly")?;
    let number = |name: &str| props.get(name).and_then(glib::Variant::get::<f64>);
    Ok(Fix {
        latitude: number("Latitude").ok_or("no latitude")?,
        longitude: number("Longitude").ok_or("no longitude")?,
        accuracy: number("Accuracy").filter(|a| a.is_finite() && *a > 0.0),
        origin: Origin::GeoClue,
    })
}

async fn set(
    connection: &gio::DBusConnection,
    path: &str,
    property: &str,
    value: glib::Variant,
) -> Result<(), String> {
    let args = (CLIENT, property, value).to_variant();
    call(connection, path, "org.freedesktop.DBus.Properties", "Set", Some(&args)).await.map(drop)
}

// Without NO_AUTO_START: GeoClue starts on demand.
async fn call(
    connection: &gio::DBusConnection,
    path: &str,
    iface: &str,
    method: &str,
    args: Option<&glib::Variant>,
) -> Result<glib::Variant, String> {
    let flags = gio::DBusCallFlags::NONE;
    let reply = connection.call_future(
        Some(NAME),
        path,
        iface,
        method,
        args,
        None,
        flags,
        dbus::TIMEOUT_MS,
    );
    reply.await.map_err(|e| dbus::readable(&e))
}
