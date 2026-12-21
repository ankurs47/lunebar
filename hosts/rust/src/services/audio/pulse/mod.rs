// The libpulse backend, on GLib's main loop (architecture.md, "Dependencies"). While followed it
// keeps one context connected: it fetches the server's defaults, sinks and sources (and with
// `streams`, the apps' streams), then follows the subscription events, fetching only the item an
// event names. A lost server clears everything and is retried; `NOFAIL` waits for one that isn't
// up yet, and `NOAUTOSPAWN` never starts one. libpulse may call back while the context is busy,
// so a context dropped mid-loop is freed from an idle callback (at once when the backend drops),
// and every callback checks it belongs to the current connection.
mod fetch;
mod requests;

use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::glib;
use libpulse_binding::context::introspect::Introspector;
use libpulse_binding::context::subscribe::InterestMaskSet;
use libpulse_binding::context::{Context, FlagSet, State};
use libpulse_binding::proplist::{Proplist, properties};
use libpulse_binding::volume::ChannelVolumes;
use libpulse_glib_binding::Mainloop;

use super::tables::Tables;
use super::{Backend, Follow, Request, Snapshot, Target};
use crate::platform::guard::Timer;
use crate::services::core::source::{Notifier, ReadyGate, Source, Write};
use requests::{InFlight, REQUEST_TIMEOUT};

const RETRY: Duration = Duration::from_secs(2);

/// Identifies the connection that made a callback: only its identity is used, to tell the current
/// connection from an older one whose late callbacks are ignored.
type Link = Weak<()>;

struct Connection {
    token: Rc<()>,
    // Declared before the main loop, so it's freed first.
    context: RefCell<Context>,
    _mainloop: Mainloop,
}

impl Connection {
    /// Whether `link` was handed out for this connection.
    fn is(&self, link: &Link) -> bool {
        std::ptr::eq(Rc::as_ptr(&self.token), link.as_ptr())
    }

    fn close(&self) {
        let mut context = self.context.borrow_mut();
        context.set_state_callback(None);
        context.set_subscribe_callback(None);
        context.disconnect();
    }

    // Frees the context from an idle callback, since this may run inside one of its callbacks.
    // Only while the main loop runs: an idle source added after it stopped never runs, and leaks.
    fn close_later(self: Rc<Self>) {
        glib::idle_add_local_once(move || self.close());
    }
}

pub struct Pulse {
    connection: RefCell<Option<Rc<Connection>>>,
    ready: Cell<bool>,
    available: Cell<bool>,
    /// List fetches started since the connection became ready, not yet ended.
    loading: Cell<usize>,
    /// Whether the server's loss was logged, so retries don't log it again.
    loss_logged: Cell<bool>,
    follow: Cell<Follow>,
    tables: RefCell<Tables>,
    volumes: RefCell<HashMap<Target, ChannelVolumes>>,
    notifier: Notifier,
    in_flight: InFlight,
    /// Open once the connection is ready and its first fetches are done.
    gate: ReadyGate,
    retry: Timer,
    weak: Weak<Pulse>,
}

impl Pulse {
    pub fn new() -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            connection: RefCell::default(),
            ready: Cell::default(),
            available: Cell::default(),
            loading: Cell::default(),
            loss_logged: Cell::default(),
            follow: Cell::default(),
            tables: RefCell::default(),
            volumes: RefCell::default(),
            notifier: Notifier::default(),
            in_flight: InFlight::new(REQUEST_TIMEOUT),
            gate: ReadyGate::new(REQUEST_TIMEOUT, "the audio server isn't available"),
            retry: Timer::default(),
            weak: weak.clone(),
        })
    }

    fn connection(&self) -> Option<Rc<Connection>> {
        self.connection.borrow().clone()
    }

    /// Whether `link` is the connection now; callbacks of an older one are ignored.
    fn is_current(&self, link: &Link) -> bool {
        self.connection().is_some_and(|c| c.is(link))
    }

    fn connect(&self) {
        match self.new_context() {
            Ok(connection) => *self.connection.borrow_mut() = Some(Rc::new(connection)),
            Err(e) => {
                self.log_loss(&format!("can't connect to the audio server: {e}"));
                self.retry_later();
            }
        }
    }

    fn new_context(&self) -> Result<Connection, String> {
        let token = Rc::new(());
        let link = Rc::downgrade(&token);
        let mainloop = Mainloop::new(None).ok_or("no main loop")?;
        let mut props = Proplist::new().ok_or("no property list")?;
        let _ = props.set_str(properties::APPLICATION_NAME, "Lunebar");
        let _ = props.set_str(properties::APPLICATION_ID, "dev.lunebar.Lunebar");
        let mut context =
            Context::new_with_proplist(&mainloop, "Lunebar", &props).ok_or("no context")?;
        let state_link = link.clone();
        let weak = self.weak.clone();
        context.set_state_callback(Some(Box::new(move || {
            if let Some(p) = weak.upgrade() {
                p.state_changed(&state_link);
            }
        })));
        let weak = self.weak.clone();
        context.set_subscribe_callback(Some(Box::new(move |facility, operation, index| {
            if let Some(p) = weak.upgrade().filter(|p| p.is_current(&link)) {
                p.event(facility, operation, index);
            }
        })));
        context
            // Wait for a server to appear, but never start one: a bar mustn't spawn daemons.
            .connect(None, FlagSet::NOFAIL | FlagSet::NOAUTOSPAWN, None)
            .map_err(|e| e.to_string().unwrap_or_else(|| format!("error {}", e.0)))?;
        Ok(Connection { token, context: RefCell::new(context), _mainloop: mainloop })
    }

    fn disconnect(&self) {
        self.retry.stop();
        self.ready.set(false);
        self.gate.close("lost the audio server");
        self.in_flight.fail_all("lost the audio server");
        if let Some(connection) = self.connection.borrow_mut().take() {
            connection.close_later();
        }
    }

    fn retry_later(&self) {
        let weak = self.weak.clone();
        self.retry.once(RETRY, move || {
            let Some(p) = weak.upgrade() else { return };
            if p.connection().is_none() && p.wanted() {
                p.connect();
            }
        });
    }

    fn wanted(&self) -> bool {
        let follow = self.follow.get();
        follow.devices || follow.streams
    }

    fn state_changed(&self, link: &Link) {
        let Some(connection) = self.connection().filter(|c| c.is(link)) else {
            return;
        };
        // Busy: connecting or disconnecting, whose states need nothing done.
        let Ok(context) = connection.context.try_borrow() else { return };
        let state = context.get_state();
        drop(context);
        match state {
            State::Ready => self.became_ready(),
            State::Failed | State::Terminated => self.lost(),
            _ => {}
        }
    }

    fn became_ready(&self) {
        log::info!(target: "audio", "connected to the audio server");
        self.loss_logged.set(false);
        self.ready.set(true);
        self.available.set(true);
        self.subscribe();
        // Requests waiting for the connection go once these fetches end; an older connection's
        // unfinished fetches never will.
        self.loading.set(0);
        self.fetch_all();
    }

    fn lost(&self) {
        self.log_loss("lost the audio server; retrying");
        self.disconnect();
        self.available.set(false);
        *self.tables.borrow_mut() = Tables::default();
        self.volumes.borrow_mut().clear();
        self.notifier.notify();
        self.retry_later();
    }

    // Logged once until the server is back (services.md, "Missing services and errors").
    fn log_loss(&self, message: &str) {
        if !self.loss_logged.replace(true) {
            log::warn!(target: "audio", "{message}");
        }
    }

    fn subscribe(&self) {
        let Some(connection) = self.connection() else { return };
        let mut mask = InterestMaskSet::SERVER | InterestMaskSet::SINK | InterestMaskSet::SOURCE;
        if self.follow.get().streams {
            mask |= InterestMaskSet::SINK_INPUT | InterestMaskSet::SOURCE_OUTPUT;
        }
        connection.context.borrow_mut().subscribe(mask, |_| {});
    }

    /// The current connection's link and introspection API.
    fn introspect(&self) -> Option<(Link, Introspector)> {
        let connection = self.connection()?;
        let introspect = connection.context.borrow().introspect();
        Some((Rc::downgrade(&connection.token), introspect))
    }
}

impl Source for Pulse {
    type Snapshot = Snapshot;
    type Follow = Follow;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.notifier.listen(on_change);
    }

    fn follow(&self, follow: Follow) {
        let was = self.follow.replace(follow);
        if !self.wanted() {
            return self.disconnect();
        }
        if self.connection().is_none() {
            return self.connect();
        }
        if self.ready.get() && follow != was {
            self.subscribe();
            if follow.streams && !was.streams {
                self.fetch_streams();
            }
        }
    }

    fn snapshot(&self) -> Snapshot {
        self.tables.borrow().snapshot(self.available.get())
    }
}

impl Backend for Pulse {
    fn send(&self, request: Request) -> Write {
        // Stopped on purpose: a write that waited behind a failed one has nowhere to go.
        if !self.wanted() {
            return Box::pin(std::future::ready(Err("the audio server isn't followed".into())));
        }
        self.write(request)
    }
}

impl Drop for Pulse {
    fn drop(&mut self) {
        // At once: the services drop after the main loop has stopped, and no callback is running.
        if let Some(connection) = self.connection.get_mut().take() {
            connection.close();
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::on_main_context;

    #[test]
    fn a_callback_of_a_replaced_connection_is_not_current() {
        on_main_context(|| {
            let pulse = Pulse::new();
            pulse.connect();
            let (first, _) = pulse.introspect().expect("a connection");
            assert!(pulse.is_current(&first));
            pulse.disconnect();
            pulse.connect();
            let (second, _) = pulse.introspect().expect("a new connection");
            assert!(!pulse.is_current(&first), "the old one's callbacks are ignored");
            assert!(pulse.is_current(&second));
        });
    }
}
