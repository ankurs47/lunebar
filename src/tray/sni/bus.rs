// Calls on the session bus for the tray: async, with the shared timeout, and errors as text a
// person can read (the D-Bus error name taken off).
use gtk::gio::prelude::*;
use gtk::{gio, glib};

use crate::dbus::{Props, TIMEOUT_MS, readable};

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

/// Calls `method` of `iface` at `name`'s `path`; its reply.
pub async fn call(
    connection: &gio::DBusConnection,
    at: (&str, &str, &str),
    method: &str,
    args: Option<glib::Variant>,
) -> Result<glib::Variant, String> {
    call_raw(connection, at, method, args).await.map_err(|e| readable(&e))
}

/// Calls `method` as `call` does; `Ok(false)` when the object hasn't it.
pub async fn call_if_known(
    connection: &gio::DBusConnection,
    at: (&str, &str, &str),
    method: &str,
    args: Option<glib::Variant>,
) -> Result<bool, String> {
    match call_raw(connection, at, method, args).await {
        Ok(_) => Ok(true),
        Err(e) if e.matches(gio::DBusError::UnknownMethod) => Ok(false),
        Err(e) => Err(readable(&e)),
    }
}

async fn call_raw(
    connection: &gio::DBusConnection,
    (name, path, iface): (&str, &str, &str),
    method: &str,
    args: Option<glib::Variant>,
) -> Result<glib::Variant, glib::Error> {
    connection
        .call_future(
            Some(name),
            path,
            iface,
            method,
            args.as_ref(),
            None,
            gio::DBusCallFlags::NO_AUTO_START,
            TIMEOUT_MS,
        )
        .await
}

/// An item's properties and the interface that has them. Apps implement either interface name,
/// and some fail `GetAll` as a whole for one bad property: then they're read one at a time.
pub async fn item_properties(
    connection: &gio::DBusConnection,
    name: &str,
    path: &str,
    known: Option<&'static str>,
) -> Result<(&'static str, Props), ReadError> {
    let order: Vec<&'static str> =
        known.into_iter().chain(ITEM_IFACES.into_iter().filter(|i| Some(*i) != known)).collect();
    let mut last_error = ReadError { message: String::new(), timed_out: false };
    for &iface in &order {
        match get_all(connection, name, path, iface).await {
            Ok(props) if !props.is_empty() => return Ok((iface, props)),
            Ok(_) => last_error.message = format!("no {iface}"),
            Err(e) => {
                let timed_out = e.matches(gio::IOErrorEnum::TimedOut);
                last_error = ReadError { message: readable(&e), timed_out };
            }
        }
        if last_error.timed_out {
            return Err(last_error);
        }
    }
    for &iface in &order {
        let props = one_by_one(connection, name, path, iface).await;
        if !props.is_empty() {
            return Ok((iface, props));
        }
    }
    Err(last_error)
}

async fn get_all(
    connection: &gio::DBusConnection,
    name: &str,
    path: &str,
    iface: &str,
) -> Result<Props, glib::Error> {
    let at = (name, path, "org.freedesktop.DBus.Properties");
    let reply = call_raw(connection, at, "GetAll", Some((iface,).to_variant())).await?;
    // A malformed reply is as good as none.
    let props = reply.get::<(Props,)>().map(|(p,)| p).unwrap_or_default();
    Ok(props.into_iter().map(|(k, v)| (k, crate::dbus::unboxed(v))).collect())
}

async fn one_by_one(
    connection: &gio::DBusConnection,
    name: &str,
    path: &str,
    iface: &str,
) -> Props {
    let at = (name, path, "org.freedesktop.DBus.Properties");
    let mut props = Props::new();
    for property in ITEM_PROPERTIES {
        let reply = call(connection, at, "Get", Some((iface, property).to_variant())).await;
        if let Some((value,)) = reply.ok().and_then(|r| r.get::<(glib::Variant,)>()) {
            props.insert(property.to_owned(), crate::dbus::unboxed(value));
        }
    }
    props
}
