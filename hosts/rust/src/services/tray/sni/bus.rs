// Calls on the session bus for the tray: async, with the shared timeout, and errors as text a
// person can read (the D-Bus error name taken off).
use gtk::gio::prelude::*;
use gtk::{gio, glib};

use crate::platform::dbus::{self, Object, PROPERTIES, Props, readable};

pub const ITEM_IFACES: [&str; 2] =
    ["org.kde.StatusNotifierItem", "org.freedesktop.StatusNotifierItem"];

/// The properties a host reads, for apps whose `GetAll` fails.
const ITEM_PROPERTIES: [&str; 11] = [
    "Id",
    "Title",
    "Status",
    "IconName",
    "IconPixmap",
    "IconThemePath",
    "AttentionIconName",
    "AttentionIconPixmap",
    "ToolTip",
    "Menu",
    "ItemIsMenu",
];

/// Why an item's properties couldn't be read.
pub struct ReadError {
    pub message: String,
    /// It didn't answer in time, which may pass.
    pub timed_out: bool,
}

impl ReadError {
    fn new(e: &glib::Error) -> Self {
        Self { message: readable(e), timed_out: e.matches(gio::IOErrorEnum::TimedOut) }
    }
}

/// Calls `method` of `at`; its reply.
pub async fn call(
    connection: &gio::DBusConnection,
    at: Object<'_>,
    method: &str,
    args: Option<glib::Variant>,
) -> Result<glib::Variant, String> {
    dbus::call(connection, at, method, args.as_ref()).await.map_err(|e| readable(&e))
}

/// Calls `method` as `call` does; `Ok(false)` when the object hasn't it.
pub async fn call_if_known(
    connection: &gio::DBusConnection,
    at: Object<'_>,
    method: &str,
    args: Option<glib::Variant>,
) -> Result<bool, String> {
    match dbus::call(connection, at, method, args.as_ref()).await {
        Ok(_) => Ok(true),
        Err(e) if e.matches(gio::DBusError::UnknownMethod) => Ok(false),
        Err(e) => Err(readable(&e)),
    }
}

/// An item's properties and the interface that has them. Apps implement either interface name,
/// and some fail `GetAll` as a whole for one bad property: then they're read one at a time. An
/// item that is gone or doesn't answer in time isn't asked again.
pub async fn item_properties(
    connection: &gio::DBusConnection,
    name: &str,
    path: &str,
    known: Option<&'static str>,
) -> Result<(&'static str, Props), ReadError> {
    let order: Vec<&'static str> =
        known.into_iter().chain(ITEM_IFACES.into_iter().filter(|i| Some(*i) != known)).collect();
    let at = |iface| Object { name, path, iface };
    let mut last_error = ReadError { message: String::new(), timed_out: false };
    for &iface in &order {
        match get_all(connection, at(PROPERTIES), iface).await {
            Ok(props) if !props.is_empty() => return Ok((iface, props)),
            Ok(_) => last_error.message = format!("no {iface}"),
            Err(e) if ends_reading(&e) => return Err(ReadError::new(&e)),
            Err(e) => last_error = ReadError::new(&e),
        }
    }
    for &iface in &order {
        let props = one_by_one(connection, at(PROPERTIES), iface).await?;
        if !props.is_empty() {
            return Ok((iface, props));
        }
    }
    Err(last_error)
}

/// Asking further can't help: the item didn't answer in time, or its app or object is gone. GDBus
/// apps answer `UnknownMethod` for an object they no longer have; an object without the
/// Properties interface has nothing to read either.
fn ends_reading(e: &glib::Error) -> bool {
    app_gone(e)
        || e.matches(gio::DBusError::UnknownObject)
        || e.matches(gio::DBusError::UnknownMethod)
}

/// The app didn't answer in time or has left the bus.
fn app_gone(e: &glib::Error) -> bool {
    e.matches(gio::IOErrorEnum::TimedOut)
        || e.matches(gio::DBusError::ServiceUnknown)
        || e.matches(gio::DBusError::NameHasNoOwner)
}

async fn get_all(
    connection: &gio::DBusConnection,
    properties: Object<'_>,
    iface: &str,
) -> Result<Props, glib::Error> {
    let reply = dbus::call(connection, properties, "GetAll", Some(&(iface,).to_variant())).await?;
    // A malformed reply is as good as none.
    let props = reply.get::<(Props,)>().map(|(p,)| p).unwrap_or_default();
    Ok(props.into_iter().map(|(k, v)| (k, dbus::unboxed(v))).collect())
}

async fn one_by_one(
    connection: &gio::DBusConnection,
    properties: Object<'_>,
    iface: &str,
) -> Result<Props, ReadError> {
    let mut props = Props::new();
    for property in ITEM_PROPERTIES {
        let args = (iface, property).to_variant();
        match dbus::call(connection, properties, "Get", Some(&args)).await {
            Ok(reply) => {
                if let Some((value,)) = reply.get::<(glib::Variant,)>() {
                    props.insert(property.to_owned(), dbus::unboxed(value));
                }
            }
            // Deliberately gone even for an app that only lacks `Id`: the first property, and
            // one the spec requires.
            Err(e) if ends_reading(&e) && props.is_empty() => return Err(ReadError::new(&e)),
            // Once one was read the object is there: only the app going ends it.
            Err(e) if app_gone(&e) => break,
            Err(_) => {}
        }
    }
    Ok(props)
}
