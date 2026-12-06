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
use requests::Waiting;

const RETRY: Duration = Duration::from_secs(2);

type Done = Box<dyn FnOnce(bool)>;

struct Connection {
    generation: u64,
    // Declared before the main loop, so it's freed first.
    context: RefCell<Context>,
    _mainloop: Mainloop,
}

impl Connection {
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
    generation: Cell<u64>,
    ready: Cell<bool>,
    available: Cell<bool>,
    /// List fetches started since the connection became ready, not yet ended.
    loading: Cell<usize>,
    /// Whether the server's loss was logged, so retries don't log it again.
    loss_logged: Cell<bool>,
    follow: Cell<Follow>,
    tables: RefCell<Tables>,
    volumes: RefCell<HashMap<Target, ChannelVolumes>>,
    on_change: RefCell<Option<Rc<dyn Fn()>>>,
    waiting: Waiting,
    retry: RefCell<Option<glib::SourceId>>,
    weak: Weak<Pulse>,
}

impl Pulse {
    pub fn new() -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            connection: RefCell::default(),
            generation: Cell::default(),
            ready: Cell::default(),
            available: Cell::default(),
            loading: Cell::default(),
            loss_logged: Cell::default(),
            follow: Cell::default(),
            tables: RefCell::default(),
            volumes: RefCell::default(),
            on_change: RefCell::default(),
            waiting: Waiting::default(),
            retry: RefCell::default(),
            weak: weak.clone(),
        })
    }

    fn connection(&self) -> Option<Rc<Connection>> {
        self.connection.borrow().clone()
    }

    /// Whether `generation` is the connection now; callbacks of an older one are ignored.
    fn is_current(&self, generation: u64) -> bool {
        self.connection().is_some_and(|c| c.generation == generation)
    }

    fn connect(&self) {
        let generation = self.generation.get() + 1;
        self.generation.set(generation);
        match self.new_context(generation) {
            Ok(connection) => *self.connection.borrow_mut() = Some(Rc::new(connection)),
            Err(e) => {
                self.log_loss(&format!("can't connect to the audio server: {e}"));
                self.retry_later();
            }
        }
    }

    fn new_context(&self, generation: u64) -> Result<Connection, String> {
        let mainloop = Mainloop::new(None).ok_or("no main loop")?;
        let mut props = Proplist::new().ok_or("no property list")?;
        let _ = props.set_str(properties::APPLICATION_NAME, "Lunebar");
        let _ = props.set_str(properties::APPLICATION_ID, "dev.lunebar.Lunebar");
        let mut context =
            Context::new_with_proplist(&mainloop, "Lunebar", &props).ok_or("no context")?;
        let weak = self.weak.clone();
        context.set_state_callback(Some(Box::new(move || {
            if let Some(p) = weak.upgrade() {
                p.state_changed(generation);
            }
        })));
        let weak = self.weak.clone();
        context.set_subscribe_callback(Some(Box::new(move |facility, operation, index| {
            if let Some(p) = weak.upgrade().filter(|p| p.is_current(generation)) {
                p.event(facility, operation, index);
            }
        })));
        context
            // Wait for a server to appear, but never start one: a bar mustn't spawn daemons.
            .connect(None, FlagSet::NOFAIL | FlagSet::NOAUTOSPAWN, None)
            .map_err(|e| e.to_string().unwrap_or_else(|| format!("error {}", e.0)))?;
        Ok(Connection { generation, context: RefCell::new(context), _mainloop: mainloop })
    }

    fn disconnect(&self) {
        if let Some(source) = self.retry.borrow_mut().take() {
            source.remove();
        }
        self.ready.set(false);
        self.waiting.fail_all();
        if let Some(connection) = self.connection.borrow_mut().take() {
            connection.close_later();
        }
    }

    fn retry_later(&self) {
        let weak = self.weak.clone();
        let source = glib::timeout_add_local_once(RETRY, move || {
            let Some(p) = weak.upgrade() else { return };
            p.retry.borrow_mut().take();
            if p.connection().is_none() && p.wanted() {
                p.connect();
            }
        });
        if let Some(old) = self.retry.borrow_mut().replace(source) {
            old.remove();
        }
    }

    fn wanted(&self) -> bool {
        let follow = self.follow.get();
        follow.devices || follow.streams
    }

    fn state_changed(&self, generation: u64) {
        let Some(connection) = self.connection().filter(|c| c.generation == generation) else {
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
        self.changed();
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

    /// The current connection's generation and introspection API.
    fn introspect(&self) -> Option<(u64, Introspector)> {
        let connection = self.connection()?;
        let introspect = connection.context.borrow().introspect();
        Some((connection.generation, introspect))
    }

    fn changed(&self) {
        let on_change = self.on_change.borrow().clone();
        if let Some(f) = on_change {
            f();
        }
    }
}

impl Backend for Pulse {
    fn listen(&self, on_change: Rc<dyn Fn()>) {
        *self.on_change.borrow_mut() = Some(on_change);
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

    fn send(&self, request: Request, done: Done) {
        // Stopped on purpose: a write that waited behind a failed one has nowhere to go.
        if !self.wanted() {
            return done(false);
        }
        if self.ready.get() && self.loading.get() == 0 {
            self.run(request, done);
        } else {
            self.wait(request, done);
        }
    }
}

impl Drop for Pulse {
    fn drop(&mut self) {
        if let Some(source) = self.retry.get_mut().take() {
            source.remove();
        }
        // At once: the services drop after the main loop has stopped, and no callback is running.
        if let Some(connection) = self.connection.get_mut().take() {
            connection.close();
        }
    }
}
