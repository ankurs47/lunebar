// Protocols GTK doesn't bind, on GDK's own Wayland connection (architecture.md): the connection,
// an event queue pumped from the GLib main loop, and the registry probe.
mod globals;
mod source;

use std::cell::RefCell;
use std::os::fd::AsRawFd;
use std::rc::Rc;
use std::sync::Mutex;

use futures_channel::oneshot;
use gtk::glib;
use gtk::prelude::*;
use wayland_client::backend::WaylandError;
use wayland_client::protocol::wl_callback::{self, WlCallback};
use wayland_client::{Connection, EventQueue, Proxy, QueueHandle};

#[cfg(test)]
pub use globals::Global;
pub use globals::{Globals, Probe, Registry, probe};
use source::QueueSource;

/// GDK's connection, shared: requests made on it go out on GDK's socket.
pub fn connection(display: &gtk::gdk::Display) -> Option<Connection> {
    let display = display.downcast_ref::<gdk_wayland::WaylandDisplay>()?;
    let backend = display.wl_display()?.backend().upgrade()?;
    Some(Connection::from_backend(backend))
}

struct Queue<S> {
    queue: EventQueue<S>,
    state: S,
}

/// An event queue on GDK's connection and the state its events are dispatched to, run from the
/// main loop (source.rs). One per backend: every object it binds, the registry included, lives on
/// it.
pub struct Pump<S: 'static> {
    queue: Rc<RefCell<Queue<S>>>,
    connection: Connection,
    _source: QueueSource,
}

impl<S: 'static> Pump<S> {
    /// After each dispatch, `changes` takes what the events changed from the state, and `apply`
    /// gets it once the queue is no longer borrowed, so it may call back into the pump.
    pub fn new<T: 'static>(
        connection: &Connection,
        state: S,
        changes: impl Fn(&mut S) -> Option<T> + 'static,
        apply: impl Fn(T) + 'static,
    ) -> Self {
        let queue = Rc::new(RefCell::new(Queue { queue: connection.new_event_queue(), state }));
        let fd = connection.backend().poll_fd().as_raw_fd();
        let weak = Rc::downgrade(&queue);
        let pending = move || {
            weak.upgrade().is_some_and(|q| q.try_borrow().is_ok_and(|q| has_events(&q.queue)))
        };
        let weak = Rc::downgrade(&queue);
        let dispatch = move || {
            let Some(queue) = weak.upgrade() else { return glib::ControlFlow::Break };
            let dispatched = read_and_dispatch(&mut queue.borrow_mut());
            let changed = match dispatched {
                Ok(()) => changes(&mut queue.borrow_mut().state),
                Err(e) => {
                    log::error!("Wayland connection: {e}");
                    return glib::ControlFlow::Break;
                }
            };
            if let Some(changed) = changed {
                apply(changed);
            }
            glib::ControlFlow::Continue
        };
        let source = QueueSource::attach(fd, pending, dispatch);
        Self { queue, connection: connection.clone(), _source: source }
    }

    /// Runs `f` on the state, with the queue's handle for new objects; then sends the requests.
    pub fn with<R>(&self, f: impl FnOnce(&mut S, &QueueHandle<S>) -> R) -> R {
        let mut queue = self.queue.borrow_mut();
        let handle = queue.queue.handle();
        let result = f(&mut queue.state, &handle);
        if let Err(e) = self.connection.flush() {
            log::warn!("Wayland connection: {e}");
        }
        result
    }

    pub fn connection(&self) -> &Connection {
        &self.connection
    }
}

// Whether events wait in `queue`: preparing a read fails then. A prepared read is cancelled on
// drop, which never waits.
fn has_events<S>(queue: &EventQueue<S>) -> bool {
    queue.prepare_read().is_none()
}

// Dispatches what GDK already read, reads what's left on the socket, and dispatches that.
fn read_and_dispatch<S>(queue: &mut Queue<S>) -> Result<(), String> {
    let Queue { queue, state } = queue;
    queue.dispatch_pending(state).map_err(|e| e.to_string())?;
    if let Some(guard) = queue.prepare_read() {
        match guard.read() {
            Ok(_) => {}
            Err(WaylandError::Io(e)) if e.kind() == std::io::ErrorKind::WouldBlock => {}
            Err(e) => return Err(e.to_string()),
        }
    }
    queue.dispatch_pending(state).map_err(|e| e.to_string())?;
    Ok(())
}

/// A Wayland `array` argument of u32s (states, coordinates), in native byte order.
pub fn u32s(bytes: &[u8]) -> Vec<u32> {
    bytes.as_chunks::<4>().0.iter().map(|c| u32::from_ne_bytes(*c)).collect()
}

/// A `wl_display.sync` callback's user data: fires once the compositor has answered every request
/// sent before it.
pub struct Synced(Mutex<Option<oneshot::Sender<()>>>);

impl Synced {
    /// Asks for a sync on `handle`'s queue; the receiver completes when it's answered.
    pub fn request<S>(connection: &Connection, handle: &QueueHandle<S>) -> oneshot::Receiver<()>
    where
        S: wayland_client::Dispatch<WlCallback, Synced> + 'static,
    {
        let (sender, receiver) = oneshot::channel();
        connection.display().sync(handle, Synced(Mutex::new(Some(sender))));
        receiver
    }

    /// For a state's `Dispatch<WlCallback, Synced>`.
    pub fn answer(&self, event: &wl_callback::Event) {
        if let wl_callback::Event::Done { .. } = event
            && let Some(sender) = self.0.lock().ok().and_then(|mut s| s.take())
        {
            let _ = sender.send(());
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn u32s_read_native_order_and_drop_a_partial_tail() {
        let mut bytes: Vec<u8> = [2u32, 3].iter().flat_map(|s| s.to_ne_bytes()).collect();
        bytes.push(9);
        assert_eq!(u32s(&bytes), vec![2, 3]);
    }
}
