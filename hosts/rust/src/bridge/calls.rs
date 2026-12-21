// The two kinds of host function that report later (host.md, "Calls that report later"), each
// registered through one function that takes the trailing callback (and token, for requests) off
// the arguments and speaks the protocol, so a handler only does its own part:
// - a request (`add_async`) answers once, `ok` with its value or `err`;
// - a subscription (`add_subscription`) returns its handle at once and reports on it (those that
//   open asynchronously use `open_async`, reporting `ready` or `err` and ending on `free`).
// What it reports arrives on the same callback, through `Events`; a stream reports `ended` last.
use std::future::Future;
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::guards::{Opening, Task, Timer};
use super::handles::Resource;
use super::{Bridge, Handle, add};
use crate::engine::{Delivery, Host};
use crate::value::{Args, HostError, Value};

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
        let handle = bridge.handles.finish(self.id);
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
    f: impl Fn(&Rc<Bridge>, Args, &gio::Cancellable) -> Result<F, HostError> + 'static,
) where
    F: Future<Output = Result<Value, HostError>> + 'static,
{
    add(host, weak, name, move |b, mut args| {
        let (callback, token) = (args.pop_u32()?, args.pop_u32()?);
        let cancel = b.handles.cancellable(token);
        let work = f(b, args, &cancel)?;
        spawn_call(b, callback, cancel, async move { work.await.map_err(|e| e.in_function(name)) });
        Ok(Value::Null)
    });
}

/// Runs `work` to open a subscription asynchronously under `events`'s handle id. Freeing the
/// handle while `work` is in flight cancels `cancel` and aborts the task; once `work` succeeds,
/// the opened resource replaces the pending handle and `ready` is delivered (or `err` on failure,
/// after removing the handle).
pub(super) fn open_async<F>(
    b: &Rc<Bridge>,
    name: &'static str,
    events: Events,
    cancel: gio::Cancellable,
    work: F,
) -> Handle
where
    F: Future<Output = Result<Handle, HostError>> + 'static,
{
    let (weak, id, callback) = (Rc::downgrade(b), events.id, events.callback);
    let guard = cancel.clone();
    let task = glib::spawn_future_local(async move {
        let result = gio::CancellableFuture::new(work, guard.clone())
            .await
            .unwrap_or_else(|_| Err(HostError::cancelled()));
        let Some(bridge) = weak.upgrade() else { return };
        if guard.is_cancelled() {
            return;
        }
        let _old = bridge.handles.finish(id);
        match result {
            Ok(handle) => {
                bridge.handles.put(id, handle);
                bridge.deliver(Delivery::new(callback, "ready", Value::Null));
            }
            Err(e) => {
                bridge.deliver(Delivery::new(callback, "err", e.in_function(name).to_value()));
            }
        }
    });
    Handle::new(Opening::new(cancel, task))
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

// Runs `call`: its result reaches `callback` as `ok` or `err`. Cancelling `cancellable` (its owner went)
// drops the call; so does shutdown.
fn spawn_call<F>(b: &Rc<Bridge>, callback: u32, cancellable: gio::Cancellable, call: F)
where
    F: Future<Output = Result<Value, HostError>> + 'static,
{
    let id = b.handles.reserve();
    let weak = Rc::downgrade(b);
    let task = glib::spawn_future_local(async move {
        let result = gio::CancellableFuture::new(call, cancellable)
            .await
            .unwrap_or_else(|_| Err(HostError::cancelled()));
        let Some(bridge) = weak.upgrade() else { return };
        bridge.handles.finish(id);
        bridge.deliver(match result {
            Ok(value) => Delivery::new(callback, "ok", value),
            Err(e) => Delivery::new(callback, "err", e.to_value()),
        });
    });
    b.handles.put(id, Handle::new(Task::new(task)));
}
