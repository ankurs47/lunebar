// What the backend asks BlueZ. Each request waits for the client first. Connecting, disconnecting
// and pairing mark the device busy while they run and wait up to a minute: a profile may take a
// while to come up, and a pairing may wait on a code entered elsewhere (an agent such as blueman's;
// Lunebar registers none). Errors are BlueZ's reasons.
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::glib::variant::{ObjectPath, ToVariant};
use gtk::{gio, glib};

use super::Request;
use super::bluez::Bluez;
use super::convert::{self, ADAPTER, DEVICE};
use crate::platform::dbus;
use crate::services::core::source::Write;

const LONG_TIMEOUT_MS: i32 = 60_000;

pub fn send(weak: Weak<Bluez>, request: Request) -> Write {
    Box::pin(async move {
        let ready = live(&weak)?.ready();
        ready.await?;
        match request {
            Request::SetPowered(on) => set(&adapter(&weak)?, "Powered", on).await,
            Request::SetTrusted(id, on) => set(&device(&weak, &id)?.1, "Trusted", on).await,
            Request::Connect(id) => long_call(&weak, &id, "Connect").await,
            Request::Disconnect(id) => long_call(&weak, &id, "Disconnect").await,
            Request::Pair(id) => pair(&weak, &id).await,
            Request::Forget(id) => forget(&weak, &id).await,
        }
    })
}

fn live(weak: &Weak<Bluez>) -> Result<Rc<Bluez>, String> {
    weak.upgrade().ok_or_else(|| "stopped".to_owned())
}

fn adapter(weak: &Weak<Bluez>) -> Result<gio::DBusProxy, String> {
    let bluez = live(weak)?;
    let path = convert::adapter(&bluez.objects()).map(|a| a.path.clone());
    path.and_then(|p| bluez.proxy(&p, ADAPTER)).ok_or_else(|| "no Bluetooth adapter".to_owned())
}

// The device's path and proxy.
fn device(weak: &Weak<Bluez>, address: &str) -> Result<(String, gio::DBusProxy), String> {
    let bluez = live(weak)?;
    let path = convert::device_path(&bluez.objects(), address);
    let found = path.and_then(|p| Some((p.clone(), bluez.proxy(&p, DEVICE)?)));
    found.ok_or_else(|| "no such device".to_owned())
}

async fn set(proxy: &gio::DBusProxy, property: &str, on: bool) -> Result<(), String> {
    dbus::set_property(proxy, property, on.to_variant()).await.map_err(|e| dbus::readable(&e))
}

async fn call(
    proxy: &gio::DBusProxy,
    method: &str,
    args: Option<glib::Variant>,
    timeout: i32,
) -> Result<(), String> {
    let flags = gio::DBusCallFlags::NO_AUTO_START;
    let result = proxy.call_future(method, args.as_ref(), flags, timeout).await;
    result.map(drop).map_err(|e| dbus::readable(&e))
}

async fn long_call(weak: &Weak<Bluez>, address: &str, method: &str) -> Result<(), String> {
    let (_, proxy) = device(weak, address)?;
    let _busy = live(weak)?.busy(address);
    call(&proxy, method, None, LONG_TIMEOUT_MS).await
}

async fn pair(weak: &Weak<Bluez>, address: &str) -> Result<(), String> {
    let (_, proxy) = device(weak, address)?;
    let _busy = live(weak)?.busy(address);
    call(&proxy, "Pair", None, LONG_TIMEOUT_MS).await?;
    set(&proxy, "Trusted", true).await
}

async fn forget(weak: &Weak<Bluez>, address: &str) -> Result<(), String> {
    let (path, _) = device(weak, address)?;
    let path = ObjectPath::try_from(path).map_err(|_| "no such device".to_owned())?;
    let args = (path,).to_variant();
    let removed = dbus::call_on(&adapter(weak)?, "RemoveDevice", Some(&args)).await;
    removed.map(drop).map_err(|e| dbus::readable(&e))
}
