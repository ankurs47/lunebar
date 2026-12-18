// Host functions for `bar.dbus` (api.md, "D-Bus"). D-Bus values cross as JSON text, which the JS
// layer parses. Proxies, name watches and object trees are openings, calls and sets requests
// (calls.rs).
use std::cell::Cell;
use std::future::Future;
use std::rc::{Rc, Weak};

use gtk::{gio, glib};
use serde_json::{Value as Json, json};

use super::{Bridge, Events, Handle, add_async, add_opening};
use crate::dbus::NameWatch;
use crate::engine::{Args, Host, HostError, Value};
use crate::host::dbus_objects::Objects;
use crate::host::dbus_proxy::{Address, Proxy};
use crate::host::pick;

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    add_opening(host, weak, "dbus_proxy", open_proxy);
    add_async(host, weak, "dbus_call", call);
    add_async(host, weak, "dbus_set", set);
    add_opening(host, weak, "dbus_watch_name", watch_name);
    add_opening(host, weak, "dbus_objects", open_objects);
}

// dbus_proxy(bus, name, path, iface): the proxy; `properties` with all of them, first as it opens
// and then after each change, and `signal` with `[name, args]`.
fn open_proxy(
    b: &Rc<Bridge>,
    args: Args,
    events: Events,
    cancel: &gio::Cancellable,
) -> Result<impl Future<Output = Result<Handle, HostError>> + use<>, HostError> {
    let connecting = b.buses.connection(&args.string(0)?, cancel)?;
    let to = Address { name: args.string(1)?, path: args.string(2)?, iface: args.string(3)? };
    let cancel = cancel.clone();
    Ok(async move {
        let properties_to = events.to("properties");
        let on_properties = move |all: Json| properties_to(all.to_string());
        let signal_to = events.to("signal");
        let on_signal = move |name, args| signal_to(json!([name, args]).to_string());
        let proxy = Proxy::open(connecting.await?, &cancel, to, on_properties, on_signal).await?;
        events.to("properties")(proxy.properties().to_string());
        Ok(Handle::new(proxy))
    })
}

// dbus_call(proxy, method, args): the values it answered, a list, as JSON text.
fn call(
    b: &Rc<Bridge>,
    args: Args,
    _: &gio::Cancellable,
) -> Result<impl Future<Output = Result<Value, HostError>> + use<>, HostError> {
    let (id, method) = (args.u32(0)?, args.string(1)?);
    let Json::Array(values) = parsed(&args.string(2)?)? else {
        return Err(HostError::invalid("the arguments as a list"));
    };
    let calling =
        b.handles.with_dbus_proxy(id, |proxy| proxy.call(method, values)).ok_or_else(closed)?;
    Ok(async move { Ok(Json::Array(calling.await?).to_string().into()) })
}

// dbus_set(proxy, property, value): null once the daemon took it.
fn set(
    b: &Rc<Bridge>,
    args: Args,
    _: &gio::Cancellable,
) -> Result<impl Future<Output = Result<Value, HostError>> + use<>, HostError> {
    let (id, property, value) = (args.u32(0)?, args.string(1)?, parsed(&args.string(2)?)?);
    let setting =
        b.handles.with_dbus_proxy(id, |proxy| proxy.set(property, value)).ok_or_else(closed)?;
    Ok(async move {
        setting.await?;
        Ok(Value::Null)
    })
}

// dbus_watch_name(bus, name): the watch; then `owner` with whether the name has one, first when
// known. On a bus that can't be reached, no name has one.
fn watch_name(
    b: &Rc<Bridge>,
    args: Args,
    events: Events,
    cancel: &gio::Cancellable,
) -> Result<impl Future<Output = Result<Handle, HostError>> + use<>, HostError> {
    let (connecting, name) = (b.buses.connection(&args.string(0)?, cancel)?, args.string(1)?);
    let bus = args.string(0)?;
    Ok(async move {
        let owner_to = events.to("owner");
        let watch = match connecting.await {
            Ok(connection) => NameWatch::new(&connection, &name, move |o| owner_to(o.is_some())),
            Err(e) => {
                log::warn!(target: "dbus", "can't watch {name}: no {bus} bus: {}", e.message());
                owner_to(false);
                NameWatch::none()
            }
        };
        Ok(Handle::new(watch))
    })
}

// dbus_objects(bus, name, path, pick): the tree's handle; then `tree` with the tree, picked by the
// jq program `pick` when given, first at once and then after each change; or `failed` with the
// error when the pick fails.
fn open_objects(
    b: &Rc<Bridge>,
    args: Args,
    events: Events,
    cancel: &gio::Cancellable,
) -> Result<impl Future<Output = Result<Handle, HostError>> + use<>, HostError> {
    let connecting = b.buses.connection(&args.string(0)?, cancel)?;
    let (name, path, program) = (args.string(1)?, args.string(2)?, args.opt_string(3)?);
    let cancel = cancel.clone();
    Ok(async move {
        let on_tree = Rc::new(tree_events(events, program));
        let sends = on_tree.clone();
        let objects =
            Objects::open(connecting.await?, &cancel, name, path, move |t| sends(t)).await?;
        on_tree(objects.tree());
        Ok(Handle::new(objects))
    })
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
                Ok(text) => events.to("tree")(text),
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
