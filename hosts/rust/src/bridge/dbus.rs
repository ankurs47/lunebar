// Host functions for `bar.dbus` (api.md, "D-Bus"). Large D-Bus values cross via `Value::Json`,
// parsed directly inside the JS engine. Proxies, name watches and object trees are subscriptions
// opened asynchronously (`calls::open_async`); calls and sets are requests (calls.rs).
use std::cell::Cell;
use std::rc::{Rc, Weak};

use gtk::{gio, glib};
use serde_json::{Value as Json, json};

use super::bindings::{HostFuture, dbus as host_dbus};
use super::calls::open_async;
use super::{Bridge, Events, Handle};
use crate::engine::Host;
use crate::host::dbus::objects::Objects;
use crate::host::dbus::proxy::{Address, Proxy};
use crate::host::pick;
use crate::platform::dbus::NameWatch;
use crate::value::{HostError, Value};

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    host_dbus::register(host, weak, Rc::new(Handlers));
}

struct Handlers;

impl host_dbus::Handlers for Handlers {
    fn dbus_proxy(
        &self,
        b: &Rc<Bridge>,
        bus: String,
        name: String,
        path: String,
        iface: String,
        events: Events,
    ) -> Result<Handle, HostError> {
        let cancel = gio::Cancellable::new();
        let connecting = b.buses.connection(&bus, &cancel)?;
        let to = Address { name, path, iface };
        let open_cancel = cancel.clone();
        let on_events = events.clone();
        Ok(open_async(b, "dbus_proxy", events, cancel, async move {
            let properties_to = on_events.to("properties");
            let on_properties = move |all: Json| properties_to(Value::Json(all.to_string()));
            let signal_to = on_events.to("signal");
            let on_signal =
                move |name, args| signal_to(Value::Json(json!([name, args]).to_string()));
            let proxy =
                Proxy::open(connecting.await?, &open_cancel, to, on_properties, on_signal).await?;
            on_events.to("properties")(Value::Json(proxy.properties().to_string()));
            Ok(Handle::new(proxy))
        }))
    }

    fn dbus_call(
        &self,
        b: &Rc<Bridge>,
        proxy: u32,
        method: String,
        args: String,
        _: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        let Json::Array(values) = parsed(&args)? else {
            return Err(HostError::invalid("the arguments as a list"));
        };
        let calling =
            b.handles.with_dbus_proxy(proxy, |p| p.call(method, values)).ok_or_else(closed)?;
        Ok(Box::pin(async move { Ok(Value::Json(Json::Array(calling.await?).to_string())) }))
    }

    fn dbus_set(
        &self,
        b: &Rc<Bridge>,
        proxy: u32,
        property: String,
        value: String,
        _: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        let value = parsed(&value)?;
        let setting =
            b.handles.with_dbus_proxy(proxy, |p| p.set(property, value)).ok_or_else(closed)?;
        Ok(Box::pin(async move {
            setting.await?;
            Ok(Value::Null)
        }))
    }

    fn dbus_watch_name(
        &self,
        b: &Rc<Bridge>,
        bus: String,
        name: String,
        events: Events,
    ) -> Result<Handle, HostError> {
        let cancel = gio::Cancellable::new();
        let connecting = b.buses.connection(&bus, &cancel)?;
        let on_events = events.clone();
        Ok(open_async(b, "dbus_watch_name", events, cancel, async move {
            let owner_to = on_events.to("owner");
            let watch = match connecting.await {
                Ok(connection) => {
                    NameWatch::new(&connection, &name, move |o| owner_to(o.is_some()))
                }
                Err(e) => {
                    log::warn!(target: "dbus", "can't watch {name}: no {bus} bus: {}", e.message());
                    owner_to(false);
                    NameWatch::none()
                }
            };
            Ok(Handle::new(watch))
        }))
    }

    fn dbus_objects(
        &self,
        b: &Rc<Bridge>,
        bus: String,
        name: String,
        path: String,
        pick: Option<String>,
        events: Events,
    ) -> Result<Handle, HostError> {
        let cancel = gio::Cancellable::new();
        let connecting = b.buses.connection(&bus, &cancel)?;
        let open_cancel = cancel.clone();
        let on_events = events.clone();
        Ok(open_async(b, "dbus_objects", events, cancel, async move {
            let on_tree = Rc::new(tree_events(on_events, pick));
            let sends = on_tree.clone();
            let objects =
                Objects::open(connecting.await?, &open_cancel, name, path, move |t| sends(t))
                    .await?;
            on_tree(objects.tree());
            Ok(Handle::new(objects))
        }))
    }
}

/// Reports each tree as `tree`, picked on the pool, or the pick's error as `failed`; a pick that
/// finishes after a later tree's is dropped, so trees arrive in order.
fn tree_events(events: Events, program: Option<String>) -> impl Fn(Json) + use<> {
    let latest = Rc::new(Cell::new(0u64));
    move |tree| {
        let n = latest.get() + 1;
        latest.set(n);
        let (events, latest, program) = (events.clone(), latest.clone(), program.clone());
        glib::spawn_future_local(async move {
            let text = picked(program, tree).await;
            if latest.get() != n {
                return;
            }
            match text {
                Ok(text) => events.to("tree")(Value::Json(text)),
                Err(e) => events.to("failed")(e.to_value()),
            }
        });
    }
}

async fn picked(program: Option<String>, tree: Json) -> Result<String, HostError> {
    let Some(program) = program else { return Ok(tree.to_string()) };
    pick::apply_on_pool(program, tree.to_string()).await
}

fn parsed(text: &str) -> Result<Json, HostError> {
    serde_json::from_str(text).map_err(|e| HostError::invalid(format!("not JSON: {e}")))
}

fn closed() -> HostError {
    HostError::failed("the proxy is closed")
}
