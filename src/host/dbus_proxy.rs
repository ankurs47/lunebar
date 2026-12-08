// A D-Bus object's interface for `bar.dbus` (api.md, "D-Bus"), in JSON: gio's proxy keeps the
// properties, never starts the daemon and follows the name's owner. The object is introspected
// once, on the first call or set, so values from JS can be sent as the types it declares.
use std::cell::RefCell;
use std::rc::Rc;
use std::time::Duration;

use gtk::gio::prelude::*;
use gtk::glib::variant::ToVariant;
use gtk::{gio, glib};
use serde_json::{Map, Value as Json};

use super::variant;
use crate::dbus::TIMEOUT_MS;
use crate::dbus::introspection::Interface;
use crate::engine::HostError;

/// A proxy also fetches the properties, which a busy daemon may take a while to send.
const OPEN_TIMEOUT: Duration = Duration::from_secs(10);
const NO_AUTO_START: gio::DBusCallFlags = gio::DBusCallFlags::NO_AUTO_START;

pub struct Address {
    pub name: String,
    pub path: String,
    pub iface: String,
}

/// An open proxy. Dropping it stops its callbacks.
pub struct Proxy {
    proxy: gio::DBusProxy,
    interface: Rc<RefCell<Option<Rc<Interface>>>>,
    handlers: Vec<glib::SignalHandlerId>,
}

impl Proxy {
    /// Opens the proxy, then calls `on_properties` with all the properties when they change (an
    /// empty object while the name has no owner) and `on_signal` with each signal's name and
    /// arguments.
    pub async fn open(
        connection: gio::DBusConnection,
        to: Address,
        on_properties: impl Fn(Json) + 'static,
        on_signal: impl Fn(String, Json) + 'static,
    ) -> Result<Self, HostError> {
        let flags = gio::DBusProxyFlags::DO_NOT_AUTO_START
            | gio::DBusProxyFlags::GET_INVALIDATED_PROPERTIES;
        let making = gio::DBusProxy::new_future(
            &connection,
            flags,
            None,
            Some(&to.name),
            &to.path,
            &to.iface,
        );
        let proxy = glib::future_with_timeout(OPEN_TIMEOUT, making)
            .await
            .map_err(|_| HostError::failed(format!("no answer from {}", to.name)))??;
        proxy.set_default_timeout(TIMEOUT_MS);
        let handlers = watch(&proxy, on_properties, on_signal);
        Ok(Self { proxy, interface: Rc::default(), handlers })
    }

    pub fn properties(&self) -> Json {
        properties(&self.proxy)
    }

    /// Calls `method` with `args`; each value it answered.
    pub fn call(
        &self,
        method: String,
        args: Vec<Json>,
    ) -> impl Future<Output = Result<Vec<Json>, HostError>> + use<> {
        let (proxy, known) = (self.proxy.clone(), self.interface.clone());
        async move {
            let interface = introspected(&proxy, &known).await?;
            let inputs = interface.inputs(&method).ok_or_else(|| {
                HostError::failed(format!("{} has no method {method}", proxy.interface_name()))
            })?;
            let params = variant::arguments(&args, inputs)
                .map_err(|e| HostError::failed(format!("{method}: {e}")))?;
            let reply = proxy.call_future(&method, Some(&params), NO_AUTO_START, TIMEOUT_MS).await;
            Ok(variant::results(&reply.map_err(remote)?))
        }
    }

    /// Sets a writable property; the change arrives as the daemon announces it.
    pub fn set(
        &self,
        property: String,
        value: Json,
    ) -> impl Future<Output = Result<(), HostError>> + use<> {
        let (proxy, known) = (self.proxy.clone(), self.interface.clone());
        async move {
            let interface = introspected(&proxy, &known).await?;
            let declared = interface.property(&property).filter(|p| p.writable);
            let declared = declared.ok_or_else(|| {
                HostError::failed(format!("{property} isn't a writable property"))
            })?;
            let ty = glib::VariantTy::new(&declared.signature)
                .map_err(|_| HostError::failed(format!("{property} has a bad type")))?;
            let value = variant::from_json(&value, ty)
                .map_err(|e| HostError::failed(format!("{property}: {e}")))?;
            let params = (proxy.interface_name().as_str(), property.as_str(), value).to_variant();
            let set = "org.freedesktop.DBus.Properties.Set";
            proxy
                .call_future(set, Some(&params), NO_AUTO_START, TIMEOUT_MS)
                .await
                .map_err(remote)?;
            Ok(())
        }
    }
}

impl Drop for Proxy {
    fn drop(&mut self) {
        for handler in self.handlers.drain(..) {
            self.proxy.disconnect(handler);
        }
    }
}

pub(super) fn properties(proxy: &gio::DBusProxy) -> Json {
    let mut all = Map::new();
    for name in proxy.cached_property_names() {
        if let Some(value) = proxy.cached_property(&name) {
            all.insert(name.into(), variant::to_json(&value));
        }
    }
    Json::Object(all)
}

fn watch(
    proxy: &gio::DBusProxy,
    on_properties: impl Fn(Json) + 'static,
    on_signal: impl Fn(String, Json) + 'static,
) -> Vec<glib::SignalHandlerId> {
    let on_properties = Rc::new(on_properties);
    let on_owner = on_properties.clone();
    let changed = proxy.connect_local("g-properties-changed", false, move |args| {
        if let Some(proxy) = args.first().and_then(|v| v.get::<gio::DBusProxy>().ok()) {
            on_properties(properties(&proxy));
        }
        None
    });
    // gio notifies this once it has the new owner's properties, or has cleared the old ones'.
    let owner = proxy
        .connect_notify_local(Some("g-name-owner"), move |proxy, _| on_owner(properties(proxy)));
    let signal = proxy.connect_local("g-signal", false, move |args| {
        let name = args.get(2).and_then(|v| v.get::<String>().ok());
        let params = args.get(3).and_then(|v| v.get::<glib::Variant>().ok());
        if let (Some(name), Some(params)) = (name, params) {
            on_signal(name, Json::Array(variant::results(&params)));
        }
        None
    });
    vec![changed, owner, signal]
}

/// The proxy's interface, introspected on first use.
async fn introspected(
    proxy: &gio::DBusProxy,
    known: &RefCell<Option<Rc<Interface>>>,
) -> Result<Rc<Interface>, HostError> {
    if let Some(interface) = known.borrow().clone() {
        return Ok(interface);
    }
    let (path, iface) = (proxy.object_path(), proxy.interface_name());
    let interface =
        Interface::parse(&introspect(proxy).await?, &iface).map_err(HostError::failed)?;
    let interface = Rc::new(
        interface.ok_or_else(|| HostError::failed(format!("{path} has no interface {iface}")))?,
    );
    known.replace(Some(interface.clone()));
    Ok(interface)
}

/// The XML describing the proxy's object.
async fn introspect(proxy: &gio::DBusProxy) -> Result<String, HostError> {
    let reply = proxy
        .connection()
        .call_future(
            proxy.name().as_deref(),
            &proxy.object_path(),
            "org.freedesktop.DBus.Introspectable",
            "Introspect",
            None,
            None,
            NO_AUTO_START,
            TIMEOUT_MS,
        )
        .await
        .map_err(remote)?;
    let (xml,) = reply
        .get::<(String,)>()
        .ok_or_else(|| HostError::failed("Introspect answered something else"))?;
    Ok(xml)
}

/// A D-Bus error without gio's `GDBus.Error:<name>: ` in front of its message.
fn remote(mut e: glib::Error) -> HostError {
    gio::DBusError::strip_remote_error(&mut e);
    e.into()
}

#[cfg(test)]
#[path = "dbus_proxy_tests.rs"]
mod tests;
