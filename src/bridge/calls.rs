// The three kinds of host function that report later (architecture.md, "The bridge"), each
// registered through one function that takes the trailing `token, callback` off the arguments and
// speaks the protocol, so a handler only does its own part:
// - a request (`add_async`) answers once, `ok` with its value or `err`;
// - an opening (`add_opening`) answers `ok` with the handle of what it opened, then reports on it;
// - a subscription (`add_subscription`) returns its handle at once and reports on it.
// What it reports arrives on the same callback, through `Events`; a stream reports `ended` last.
use std::future::Future;
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::guards::{Task, Timer};
use super::handles::Resource;
use super::{Bridge, Handle, add};
use crate::engine::{Args, Delivery, Host, HostError, Value};

/// Where a handle's reports go: the callback, while the bridge lives.
#[derive(Clone)]
pub struct Events {
    weak: Weak<Bridge>,
    callback: u32,
    id: u32,
}

impl Events {
    pub fn callback(&self) -> u32 {
        self.callback
    }

    /// A function reporting its payload as `kind`.
    pub fn to<T: Into<Value>>(&self, kind: &'static str) -> impl Fn(T) + use<T> {
        let (weak, callback) = (self.weak.clone(), self.callback);
        move |payload| {
            if let Some(bridge) = weak.upgrade() {
                bridge.deliver(Delivery::new(callback, kind, payload));
            }
        }
    }

    /// Reports `ended` with `payload`, last: the handle is forgotten, as what it held is done (a
    /// stream closed, a timer fired).
    pub fn end(&self, payload: Value) {
        let Some(bridge) = self.weak.upgrade() else { return };
        let handle = bridge.handles.forget(self.id);
        // A stream's handle is still running the call that ended it: dropped later.
        if handle.as_ref().is_some_and(|h| h.kind() != Timer::KIND) {
            glib::idle_add_local_once(move || drop(handle));
        }
        bridge.deliver(Delivery::new(self.callback, "ended", payload));
    }
}

/// Adds a request: `name(...args, token, callback)`. `f` checks the arguments and returns the
/// work; its result reaches `callback` as `ok` or `err`, unless `token` is cancelled first.
pub fn add_async<F>(
    host: &Host,
    weak: &Weak<Bridge>,
    name: &'static str,
    f: impl Fn(&Rc<Bridge>, Args) -> Result<F, HostError> + 'static,
) where
    F: Future<Output = Result<Value, HostError>> + 'static,
{
    add(host, weak, name, move |b, mut args| {
        let (callback, token) = (args.pop_u32()?, args.pop_u32()?);
        let work = f(b, args)?;
        spawn_call(
            b,
            callback,
            token,
            async move { work.await.map_err(|e| e.from_function(name)) },
        );
        Ok(Value::Null)
    });
}

/// Adds an opening: `name(...args, token, callback)`. `f` checks the arguments and returns the
/// work of opening, given where its reports go; `callback` gets `ok` with the handle once it's open
/// (or `err`), then the reports.
pub fn add_opening<F>(
    host: &Host,
    weak: &Weak<Bridge>,
    name: &'static str,
    f: impl Fn(&Rc<Bridge>, Args, Events) -> Result<F, HostError> + 'static,
) where
    F: Future<Output = Result<Handle, HostError>> + 'static,
{
    add(host, weak, name, move |b, mut args| {
        let (callback, token) = (args.pop_u32()?, args.pop_u32()?);
        let events = Events { weak: Rc::downgrade(b), callback, id: b.handles.reserve() };
        let (weak, id) = (events.weak.clone(), events.id);
        let opening = f(b, args, events)?;
        spawn_call(b, callback, token, async move {
            let handle = opening.await.map_err(|e| e.from_function(name))?;
            // The owner may have gone as it opened: the handle is released, not just dropped, which
            // would leave a widget parented or a timer scheduled.
            let Some(bridge) = weak.upgrade() else {
                drop(handle);
                return Err(HostError::cancelled());
            };
            if bridge.handles.cancellable(token).is_cancelled() {
                drop(handle);
                return Err(HostError::cancelled());
            }
            bridge.handles.put(id, handle);
            Ok(id.into())
        });
        Ok(Value::Null)
    });
}

/// Adds a subscription: `name(...args, callback)` returns a handle at once. `f` makes what the
/// handle holds, given where its reports go.
pub fn add_subscription(
    host: &Host,
    weak: &Weak<Bridge>,
    name: &'static str,
    f: impl Fn(&Rc<Bridge>, Args, Events) -> Result<Handle, HostError> + 'static,
) {
    add(host, weak, name, move |b, mut args| {
        let callback = args.pop_u32()?;
        let id = b.handles.reserve();
        let handle = f(b, args, Events { weak: Rc::downgrade(b), callback, id })?;
        b.handles.put(id, handle);
        Ok(id.into())
    });
}

// Runs `call`: its result reaches `callback` as `ok` or `err`. Cancelling `token` (its owner went)
// drops the call; so does shutdown.
fn spawn_call<F>(b: &Rc<Bridge>, callback: u32, token: u32, call: F)
where
    F: Future<Output = Result<Value, HostError>> + 'static,
{
    let id = b.handles.reserve();
    let cancellable = b.handles.cancellable(token);
    let weak = Rc::downgrade(b);
    let task = glib::spawn_future_local(async move {
        let result = gio::CancellableFuture::new(call, cancellable)
            .await
            .unwrap_or_else(|_| Err(HostError::cancelled()));
        let Some(bridge) = weak.upgrade() else { return };
        bridge.handles.forget(id);
        bridge.deliver(match result {
            Ok(value) => Delivery::new(callback, "ok", value),
            Err(e) => Delivery::new(callback, "err", e.to_value()),
        });
    });
    b.handles.put(id, Handle::new(Task(task)));
}
