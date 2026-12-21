// What JS holds by `u32` id: everything a runtime starts that has to stop with it. One table for
// every kind, so the JS layer frees any of them with `free(id)` and shutdown frees them all. A
// handle owns its resource, which stops when dropped (guards.rs), so freeing is dropping.
use std::any::Any;
use std::cell::{Cell, RefCell};
use std::collections::HashMap;

use gtk::gio;
use gtk::prelude::*;

use super::guards::{Token, Widget};
use crate::host::dbus::proxy::Proxy;
use crate::host::net::websocket::WebSocket;
use crate::platform::io::streams::Stream;

/// What a handle can own: it stops when dropped, and `KIND` is how counts name it.
pub trait Resource: Any {
    const KIND: &'static str;

    /// What it ran has ended by itself (a timer fired, a task is done): it has nothing left to
    /// stop, so dropping it afterwards stops nothing.
    fn finish(&mut self) {}
}

pub struct Handle {
    kind: &'static str,
    resource: Box<dyn Any>,
    finish: fn(&mut dyn Any),
}

impl Handle {
    pub fn new<R: Resource>(resource: R) -> Self {
        let finish: fn(&mut dyn Any) = |any| {
            if let Some(resource) = any.downcast_mut::<R>() {
                resource.finish();
            }
        };
        Self { kind: R::KIND, resource: Box::new(resource), finish }
    }

    pub fn kind(&self) -> &'static str {
        self.kind
    }

    fn get<R: Resource>(&self) -> Option<&R> {
        self.resource.downcast_ref()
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

    /// Takes out a handle whose work ended by itself (a timer that fired, a task that finished,
    /// a stream that closed). Dropping it stops nothing the work still runs: a stream's handle
    /// is still inside the call that ended it, so the caller drops that later.
    pub fn finish(&self, id: u32) -> Option<Handle> {
        let mut handle = self.take(id)?;
        (handle.finish)(handle.resource.as_mut());
        Some(handle)
    }

    fn take(&self, id: u32) -> Option<Handle> {
        self.items.borrow_mut().remove(&id)
    }

    /// Stops and removes a handle; an unknown id (already freed) is no error.
    pub fn free(&self, id: u32) {
        // Dropped outside the borrow: dropping a stream or watch may call back into the table.
        drop(self.take(id));
    }

    pub fn free_all(&self) {
        let all: Vec<Handle> = self.items.borrow_mut().drain().map(|(_, h)| h).collect();
        drop(all);
    }

    /// `f` on the `R` that handle `id` owns, if it's one.
    pub fn with<R: Resource, T>(&self, id: u32, f: impl FnOnce(&R) -> T) -> Option<T> {
        self.items.borrow().get(&id).and_then(Handle::get).map(f)
    }

    pub fn widget(&self, id: u32) -> Option<gtk::Widget> {
        self.with(id, |w: &Widget| w.0.clone())
    }

    /// The id of `widget`'s handle, if JS made it; a search, for tests' inspection.
    pub fn widget_id(&self, widget: &gtk::Widget) -> Option<u32> {
        self.items.borrow().iter().find_map(|(id, h)| match h.get::<Widget>() {
            Some(w) if &w.0 == widget => Some(*id),
            _ => None,
        })
    }

    /// `f` on stream `id`, if it's open.
    pub fn with_stream<R>(&self, id: u32, f: impl FnOnce(&Stream) -> R) -> Option<R> {
        self.with(id, f)
    }

    /// `f` on WebSocket `id`, if it's open.
    pub fn with_websocket<R>(&self, id: u32, f: impl FnOnce(&WebSocket) -> R) -> Option<R> {
        self.with(id, f)
    }

    /// `f` on D-Bus proxy `id`, if it's open.
    pub fn with_dbus_proxy<R>(&self, id: u32, f: impl FnOnce(&Proxy) -> R) -> Option<R> {
        self.with(id, f)
    }

    /// The cancellable of token `id`, or a fresh one for 0 (no owner) or a freed token.
    pub fn cancellable(&self, id: u32) -> gio::Cancellable {
        match self.with(id, |t: &Token| t.0.clone()) {
            Some(token) => token,
            None if id != 0 => {
                let cancelled = gio::Cancellable::new();
                cancelled.cancel();
                cancelled
            }
            None => gio::Cancellable::new(),
        }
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

    #[cfg(test)]
    pub fn len(&self) -> usize {
        self.items.borrow().len()
    }

    #[cfg(test)]
    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }
}

#[cfg(test)]
mod tests {
    use std::rc::Rc;
    use std::time::Duration;

    use gtk::glib;

    use super::super::guards::{Task, Timer};
    use super::*;

    #[test]
    fn freeing_a_token_cancels_it_and_freed_tokens_stay_cancelled() {
        let handles = Handles::default();
        let token = gio::Cancellable::new();
        let id = handles.insert(Handle::new(Token(token.clone())));
        assert!(!handles.cancellable(id).is_cancelled());
        handles.free(id);
        assert!(token.is_cancelled());
        assert!(handles.cancellable(id).is_cancelled());
        assert!(!handles.cancellable(0).is_cancelled());
        handles.free(id);
        assert!(handles.is_empty());
    }

    #[test]
    fn freeing_a_timer_removes_it_and_a_fired_one_frees_quietly() {
        crate::testing::on_main_context(|| {
            let handles = Handles::default();
            let fired = Rc::new(Cell::new(false));
            let flag = fired.clone();
            let pending = glib::timeout_add_local_once(Duration::from_secs(60), || {});
            let id = handles.insert(Handle::new(Timer::new(pending)));
            handles.free(id);
            assert!(handles.is_empty());
            let id = handles.insert(Handle::new(Timer::new(glib::timeout_add_local_once(
                Duration::ZERO,
                move || flag.set(true),
            ))));
            let context = glib::MainContext::default();
            while !fired.get() {
                context.iteration(true);
            }
            handles.free(id);
            assert!(handles.is_empty());
        });
    }

    #[test]
    fn a_finished_handle_stops_nothing_when_dropped() {
        crate::testing::on_main_context(|| {
            let handles = Handles::default();
            let ran = Rc::new(Cell::new(false));
            let flag = ran.clone();
            let task = glib::spawn_future_local(async move { flag.set(true) });
            let id = handles.insert(Handle::new(Task::new(task)));
            glib::MainContext::default().iteration(false);
            drop(handles.finish(id));
            assert!(ran.get() && handles.is_empty());
            // Finishing inside the task itself, as a call that ends does, isn't an abort.
            let handles = Rc::new(Handles::default());
            let (seen, own) = (Rc::new(Cell::new(0)), handles.clone());
            let count = seen.clone();
            let id = handles.reserve();
            let task = glib::spawn_future_local(async move {
                drop(own.finish(id));
                glib::timeout_future(Duration::from_millis(1)).await;
                count.set(1);
            });
            handles.put(id, Handle::new(Task::new(task)));
            while seen.get() == 0 {
                glib::MainContext::default().iteration(true);
            }
        });
    }

    #[test]
    fn counts_by_kind() {
        let handles = Handles::default();
        handles.insert(Handle::new(Token(gio::Cancellable::new())));
        handles.insert(Handle::new(Token(gio::Cancellable::new())));
        assert_eq!(handles.counts(), [("tokens", 2)]);
        handles.free_all();
        assert!(handles.is_empty());
    }
}
