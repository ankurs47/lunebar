// What JS holds by `u32` id: everything a runtime starts that has to stop with it. One table for
// every kind, so the JS layer frees any of them with `free(id)` and shutdown frees them all.
use std::cell::{Cell, RefCell};
use std::collections::HashMap;

use gtk::gio::prelude::*;
use gtk::prelude::*;
use gtk::{gio, glib};

use crate::dbus::NameWatch;
use crate::host::dbus_objects::Objects;
use crate::host::dbus_proxy::Proxy;
use crate::host::files::FileWatch;
use crate::host::streams::Stream;
use crate::host::websocket::WebSocket;
use crate::power::Resumes;
use crate::services::Subscription;
use crate::services::feeds::Lease;

pub enum Handle {
    Timer(glib::SourceId),
    /// A cancel token: freeing it cancels the calls that took it.
    Token(gio::Cancellable),
    /// An async host call in flight; freeing it drops the call.
    Task(glib::JoinHandle<()>),
    Watch(FileWatch),
    Stream(Stream),
    WebSocket(WebSocket),
    /// `bar.dbus`'s proxies, ObjectManager trees and name watches; they stop when dropped.
    DBusProxy(Proxy),
    DBusObjects(Objects),
    NameWatch(NameWatch),
    /// Following logind's resumes, for polls; it stops when dropped.
    Resumes(Resumes),
    /// A widget JS built; freeing it takes it out of its parent, so it leaves with its owner.
    Widget(gtk::Widget),
    Signal(glib::Object, glib::SignalHandlerId),
    Controller(gtk::Widget, gtk::EventController),
    /// Something only `lunebar --test` makes (a socket server); it stops when dropped.
    Test(Box<dyn std::any::Any>),
    /// A runtime's subscription to a service's changes; it unsubscribes when dropped.
    Subscription(Subscription),
    /// A runtime's hold on a service's feed; it releases the feed when dropped.
    Lease(Lease),
    /// A `bar.ipc.on` handler's name; it frees the name when dropped.
    Ipc(super::ipc::Registration),
}

impl Handle {
    pub fn kind(&self) -> &'static str {
        match self {
            Handle::Timer(_) => "timers",
            Handle::Token(_) => "tokens",
            Handle::Task(_) => "tasks",
            Handle::Watch(_) => "watches",
            Handle::Stream(_) => "streams",
            Handle::WebSocket(_) => "websockets",
            Handle::DBusProxy(_)
            | Handle::DBusObjects(_)
            | Handle::NameWatch(_)
            | Handle::Resumes(_) => "dbus",
            Handle::Widget(_) => "widgets",
            Handle::Signal(..) | Handle::Controller(..) => "handlers",
            Handle::Test(_) => "test",
            Handle::Subscription(_) => "subscriptions",
            Handle::Lease(_) => "leases",
            Handle::Ipc(_) => "ipc",
        }
    }

    // Stops what the handle runs; watches and streams stop when dropped.
    pub(super) fn release(self) {
        match self {
            Handle::Timer(source) => source.remove(),
            Handle::Token(cancellable) => cancellable.cancel(),
            Handle::Task(task) => task.abort(),
            Handle::Widget(widget) => match widget.downcast_ref::<gtk::Window>() {
                Some(window) => window.destroy(),
                None => super::containers::unparent(&widget),
            },
            Handle::Signal(object, id) => object.disconnect(id),
            Handle::Controller(widget, controller) => widget.remove_controller(&controller),
            Handle::Watch(_)
            | Handle::Stream(_)
            | Handle::WebSocket(_)
            | Handle::DBusProxy(_)
            | Handle::DBusObjects(_)
            | Handle::NameWatch(_)
            | Handle::Resumes(_)
            | Handle::Test(_)
            | Handle::Subscription(_)
            | Handle::Lease(_)
            | Handle::Ipc(_) => {}
        }
    }
}

#[derive(Default)]
pub struct Handles {
    next: Cell<u32>,
    items: RefCell<HashMap<u32, Handle>>,
}

impl Handles {
    /// A fresh id; 0 is never one, so JS can use it for "none".
    pub fn reserve(&self) -> u32 {
        let id = self.next.get().checked_add(1).unwrap_or(1);
        self.next.set(id);
        id
    }

    pub fn insert(&self, handle: Handle) -> u32 {
        let id = self.reserve();
        self.put(id, handle);
        id
    }

    pub fn put(&self, id: u32, handle: Handle) {
        self.items.borrow_mut().insert(id, handle);
    }

    /// Takes a handle out without stopping it: a timer that fired, a task that finished.
    pub fn forget(&self, id: u32) -> Option<Handle> {
        self.items.borrow_mut().remove(&id)
    }

    /// Stops and removes a handle; an unknown id (already freed) is no error.
    pub fn free(&self, id: u32) {
        // Released outside the borrow: dropping a stream or watch may call back into the table.
        let handle = self.forget(id);
        if let Some(h) = handle {
            h.release();
        }
    }

    pub fn free_all(&self) {
        let all: Vec<Handle> = self.items.borrow_mut().drain().map(|(_, h)| h).collect();
        all.into_iter().for_each(Handle::release);
    }

    fn with<R>(&self, id: u32, f: impl FnOnce(Option<&Handle>) -> R) -> R {
        f(self.items.borrow().get(&id))
    }

    pub fn widget(&self, id: u32) -> Option<gtk::Widget> {
        self.with(id, |h| match h {
            Some(Handle::Widget(w)) => Some(w.clone()),
            _ => None,
        })
    }

    /// The id of `widget`'s handle, if JS made it; a search, for tests' inspection.
    pub fn widget_id(&self, widget: &gtk::Widget) -> Option<u32> {
        self.items.borrow().iter().find_map(|(id, h)| match h {
            Handle::Widget(w) if w == widget => Some(*id),
            _ => None,
        })
    }

    /// `f` on stream `id`, if it's open.
    pub fn with_stream<R>(&self, id: u32, f: impl FnOnce(&Stream) -> R) -> Option<R> {
        self.with(id, |h| match h {
            Some(Handle::Stream(stream)) => Some(f(stream)),
            _ => None,
        })
    }

    /// `f` on WebSocket `id`, if it's open.
    pub fn with_websocket<R>(&self, id: u32, f: impl FnOnce(&WebSocket) -> R) -> Option<R> {
        self.with(id, |h| match h {
            Some(Handle::WebSocket(socket)) => Some(f(socket)),
            _ => None,
        })
    }

    /// `f` on D-Bus proxy `id`, if it's open.
    pub fn with_dbus_proxy<R>(&self, id: u32, f: impl FnOnce(&Proxy) -> R) -> Option<R> {
        self.with(id, |h| match h {
            Some(Handle::DBusProxy(proxy)) => Some(f(proxy)),
            _ => None,
        })
    }

    /// `f` on test object `id`, if it's a `T`.
    pub fn with_test<T: 'static, R>(&self, id: u32, f: impl FnOnce(&T) -> R) -> Option<R> {
        self.with(id, |h| match h {
            Some(Handle::Test(any)) => any.downcast_ref::<T>().map(f),
            _ => None,
        })
    }

    /// The cancellable of token `id`, or a fresh one for 0 (no owner) or a freed token.
    pub fn cancellable(&self, id: u32) -> gio::Cancellable {
        self.with(id, |h| match h {
            Some(Handle::Token(c)) => c.clone(),
            _ if id != 0 => {
                let cancelled = gio::Cancellable::new();
                cancelled.cancel();
                cancelled
            }
            _ => gio::Cancellable::new(),
        })
    }

    /// Live handles by kind, for leak tests and `lunebar msg heap`.
    pub fn counts(&self) -> Vec<(&'static str, usize)> {
        let mut counts: Vec<(&'static str, usize)> = Vec::new();
        for handle in self.items.borrow().values() {
            match counts.iter_mut().find(|(k, _)| *k == handle.kind()) {
                Some((_, n)) => *n += 1,
                None => counts.push((handle.kind(), 1)),
            }
        }
        counts.sort();
        counts
    }

    pub fn len(&self) -> usize {
        self.items.borrow().len()
    }

    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn freeing_a_token_cancels_it_and_freed_tokens_stay_cancelled() {
        let handles = Handles::default();
        let token = gio::Cancellable::new();
        let id = handles.insert(Handle::Token(token.clone()));
        assert!(!handles.cancellable(id).is_cancelled());
        handles.free(id);
        assert!(token.is_cancelled());
        assert!(handles.cancellable(id).is_cancelled());
        assert!(!handles.cancellable(0).is_cancelled());
        handles.free(id);
        assert!(handles.is_empty());
    }

    #[test]
    fn counts_by_kind() {
        let handles = Handles::default();
        handles.insert(Handle::Token(gio::Cancellable::new()));
        handles.insert(Handle::Token(gio::Cancellable::new()));
        assert_eq!(handles.counts(), [("tokens", 2)]);
        handles.free_all();
        assert!(handles.is_empty());
    }
}
