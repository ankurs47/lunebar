// Host functions for `bar.dbus` (api.md, "D-Bus"). D-Bus values cross as JSON text, which the JS
// layer parses. Opening calls answer `ok` with `{ open: id }` (or `err`); what the handle reports
// later arrives on the same callback.
use std::cell::Cell;
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::glib;
use serde_json::{Value as Json, json};

use super::{Bridge, Handle, add};
use crate::dbus::NameWatch;
use crate::engine::{Args, Delivery, Host, HostError, Value};
use crate::host::dbus_objects::Objects;
use crate::host::dbus_proxy::{Address, Proxy};
use crate::host::{pick, pool};

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    add(host, weak, "dbus_proxy", open_proxy);
    add(host, weak, "dbus_call", call);
    add(host, weak, "dbus_set", set);
    add(host, weak, "dbus_watch_name", watch_name);
    add(host, weak, "dbus_objects", open_objects);
}

// dbus_proxy(bus, name, path, iface, token, callback): `ok` with `{ open, properties }`; then
// `properties` with all of them after each change and `signal` with `[name, args]`.
fn open_proxy(b: &Rc<Bridge>, args: Args) -> Result<Value, HostError> {
    let connecting = b.buses.connection(&args.string(0)?)?;
    let to = Address { name: args.string(1)?, path: args.string(2)?, iface: args.string(3)? };
    let (token, callback) = (args.u32(4)?, args.u32(5)?);
    let (weak, id) = (Rc::downgrade(b), b.handles.reserve());
    b.spawn_call(callback, token, async move {
        let on_properties = deliverer(&weak, callback, "properties");
        let signal_to = deliverer(&weak, callback, "signal");
        let on_signal = move |name, args| signal_to(json!([name, args]));
        let proxy = Proxy::open(connecting.await?, to, on_properties, on_signal).await?;
        let properties = proxy.properties().to_string();
        upgraded(&weak, token)?.handles.put(id, Handle::DBusProxy(proxy));
        Ok(Value::object([("open", id.into()), ("properties", properties.into())]))
    });
    Ok(Value::Null)
}

// dbus_call(proxy, method, args, token, callback): `ok` with the values it answered, a list.
fn call(b: &Rc<Bridge>, args: Args) -> Result<Value, HostError> {
    let (id, method) = (args.u32(0)?, args.string(1)?);
    let Json::Array(values) = parsed(&args.string(2)?)? else {
        return Err(HostError::invalid("dbus_call: the arguments as a list"));
    };
    let calling =
        b.handles.with_dbus_proxy(id, |proxy| proxy.call(method, values)).ok_or_else(closed)?;
    b.spawn_call(args.u32(4)?, args.u32(3)?, async move {
        Ok(Json::Array(calling.await?).to_string().into())
    });
    Ok(Value::Null)
}

// dbus_set(proxy, property, value, token, callback): `ok` once the daemon took it.
fn set(b: &Rc<Bridge>, args: Args) -> Result<Value, HostError> {
    let (id, property, value) = (args.u32(0)?, args.string(1)?, parsed(&args.string(2)?)?);
    let setting =
        b.handles.with_dbus_proxy(id, |proxy| proxy.set(property, value)).ok_or_else(closed)?;
    b.spawn_call(args.u32(4)?, args.u32(3)?, async move {
        setting.await?;
        Ok(Value::Null)
    });
    Ok(Value::Null)
}

// dbus_watch_name(bus, name, token, callback): `ok` with `{ open }`; then `owner` with whether the
// name has one, first when known.
fn watch_name(b: &Rc<Bridge>, args: Args) -> Result<Value, HostError> {
    let (connecting, name) = (b.buses.connection(&args.string(0)?)?, args.string(1)?);
    let (token, callback) = (args.u32(2)?, args.u32(3)?);
    let (weak, id) = (Rc::downgrade(b), b.handles.reserve());
    b.spawn_call(callback, token, async move {
        let connection = connecting.await?;
        let to = weak.clone();
        let watch = NameWatch::new(&connection, &name, move |owner| {
            if let Some(bridge) = to.upgrade() {
                bridge.deliver(Delivery::new(callback, "owner", owner.is_some()));
            }
        });
        upgraded(&weak, token)?.handles.put(id, Handle::NameWatch(watch));
        Ok(Value::object([("open", id.into())]))
    });
    Ok(Value::Null)
}

// dbus_objects(bus, name, path, pick, token, callback): `ok` with `{ open }`; then `tree` with the
// tree, picked by the jq program `pick` when given, first at once and then after each change; or
// `failed` with the error when the pick fails.
fn open_objects(b: &Rc<Bridge>, args: Args) -> Result<Value, HostError> {
    let connecting = b.buses.connection(&args.string(0)?)?;
    let (name, path, program) = (args.string(1)?, args.string(2)?, args.opt_string(3)?);
    let (token, callback) = (args.u32(4)?, args.u32(5)?);
    let (weak, id) = (Rc::downgrade(b), b.handles.reserve());
    b.spawn_call(callback, token, async move {
        let on_tree = Rc::new(tree_events(&weak, callback, program));
        let sends = on_tree.clone();
        let objects = Objects::open(connecting.await?, name, path, move |t| sends(t)).await?;
        let first = objects.tree();
        upgraded(&weak, token)?.handles.put(id, Handle::DBusObjects(objects));
        on_tree(first);
        Ok(Value::object([("open", id.into())]))
    });
    Ok(Value::Null)
}

/// Delivers each tree as `tree`, picked on the pool, or the pick's error as `failed`; a pick that
/// finishes after a later tree's is dropped, so trees arrive in order.
fn tree_events(
    weak: &Weak<Bridge>,
    callback: u32,
    program: Option<String>,
) -> impl Fn(Json) + use<> {
    let (weak, latest) = (weak.clone(), Rc::new(Cell::new(0u64)));
    move |tree| {
        let n = latest.get() + 1;
        latest.set(n);
        let (weak, latest, program) = (weak.clone(), latest.clone(), program.clone());
        glib::spawn_future_local(async move {
            let text = picked(program, tree).await;
            let Some(bridge) = weak.upgrade().filter(|_| latest.get() == n) else { return };
            match text {
                Ok(text) => bridge.deliver(Delivery::new(callback, "tree", text)),
                Err(e) => bridge.deliver(Delivery::new(callback, "failed", e.to_value())),
            }
        });
    }
}

async fn picked(program: Option<String>, tree: Json) -> Result<String, HostError> {
    let Some(program) = program else { return Ok(tree.to_string()) };
    let text = tree.to_string();
    let reduced = pool::run(move || pick::apply(&program, text.as_bytes())).await;
    reduced.map_err(|_| HostError::failed("pick panicked"))?
}

/// Delivers each value as `kind`, in JSON text.
fn deliverer(weak: &Weak<Bridge>, callback: u32, kind: &'static str) -> impl Fn(Json) + use<> {
    let weak = weak.clone();
    move |value| {
        if let Some(bridge) = weak.upgrade() {
            bridge.deliver(Delivery::new(callback, kind, value.to_string()));
        }
    }
}

/// The bridge, unless it or the call's owner went while it opened; dropping what opened closes it.
fn upgraded(weak: &Weak<Bridge>, token: u32) -> Result<Rc<Bridge>, HostError> {
    let bridge = weak.upgrade().ok_or_else(HostError::cancelled)?;
    let cancelled = bridge.handles.cancellable(token).is_cancelled();
    if cancelled { Err(HostError::cancelled()) } else { Ok(bridge) }
}

fn parsed(text: &str) -> Result<Json, HostError> {
    serde_json::from_str(text).map_err(|e| HostError::invalid(format!("not JSON: {e}")))
}

fn closed() -> HostError {
    HostError::failed("the proxy is closed")
}
