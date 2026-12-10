// The location backend (services.md, `svc.location`): while followed, a GeoClue client and the
// time zone's city, read again when `/etc/localtime` changes. GeoClue's fix wins; the time zone
// answers once GeoClue has failed, refused, or not fixed within the timeout. Until one of them
// answers nothing is published, so the fields stay pending. Stopping stops the client and keeps
// the snapshot; replies for an older start are ignored.
use std::cell::{Cell, RefCell};
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::sync::Arc;
use std::time::Duration;

use gtk::{gio, glib};

use super::time_zone::{self, Watch};
use super::{Fix, Origin, Snapshot, geoclue};
use crate::guard::Timer;
use crate::host::pool;
use crate::source::{Notifier, Source};

/// The bus GeoClue is on.
pub enum Bus {
    System,
    /// A test's private bus.
    Connection(gio::DBusConnection),
}

/// What the locator reads; tests point it at a bus and files of their own.
pub struct Settings {
    pub bus: Bus,
    /// The local zone's IANA name; run on the pool.
    pub zone: Arc<dyn Fn() -> Option<String> + Send + Sync>,
    pub tzdata: PathBuf,
    /// The file whose changes mean the zone may have changed.
    pub localtime: PathBuf,
    /// How long GeoClue has for its first fix.
    pub timeout: Duration,
}

impl Settings {
    /// The system's: the system bus, `TZ` or `/etc/localtime`, tzdata in `TZDIR`.
    pub fn system() -> Self {
        let env = |name: &str| std::env::var(name).ok();
        Self {
            bus: Bus::System,
            zone: Arc::new(move || time_zone::local_zone(env)),
            tzdata: time_zone::tzdata_dir(env),
            localtime: "/etc/localtime".into(),
            timeout: Duration::from_secs(10),
        }
    }
}

pub struct Locator {
    settings: Settings,
    /// Odd while followed.
    generation: Cell<u64>,
    session: RefCell<Option<Rc<geoclue::Session>>>,
    /// Making the client, until it's asked to start: aborted when stopped.
    startup: RefCell<Option<glib::JoinHandle<()>>>,
    /// The client while its `Start` is in flight, shared with the task waiting for it.
    starting: RefCell<Option<Rc<geoclue::Session>>>,
    geoclue: RefCell<Option<Fix>>,
    gave_up: Cell<bool>,
    /// `None` until this start's first read; then the zone's city, if it has one.
    zone: RefCell<Option<Snapshot>>,
    zone_reads: Cell<u64>,
    timeout: Timer,
    watch: RefCell<Option<Watch>>,
    snapshot: RefCell<Snapshot>,
    notifier: Notifier,
    weak: Weak<Locator>,
}

impl Locator {
    pub fn new(settings: Settings) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            settings,
            generation: Cell::default(),
            session: RefCell::default(),
            startup: RefCell::default(),
            starting: RefCell::default(),
            geoclue: RefCell::default(),
            gave_up: Cell::default(),
            zone: RefCell::default(),
            zone_reads: Cell::default(),
            timeout: Timer::default(),
            watch: RefCell::default(),
            snapshot: RefCell::default(),
            notifier: Notifier::default(),
            weak: weak.clone(),
        })
    }

    fn following(&self) -> bool {
        self.generation.get() % 2 == 1
    }

    // This start's locator, if it's still the current one.
    fn current(weak: &Weak<Self>, generation: u64) -> Option<Rc<Self>> {
        weak.upgrade().filter(|l| l.generation.get() == generation)
    }

    fn start(&self) {
        let generation = self.generation.get() + 1;
        self.generation.set(generation);
        self.geoclue.replace(None);
        self.gave_up.set(false);
        self.zone.replace(None);
        let weak = self.weak.clone();
        self.timeout.once(self.settings.timeout, move || {
            if let Some(l) = Self::current(&weak, generation) {
                log::info!(target: "location", "no fix from GeoClue yet; using the time zone");
                l.give_up();
            }
        });
        self.watch_zone(generation);
        self.read_zone(generation);
        self.start_geoclue(generation);
    }

    fn stop(&self) {
        self.generation.set(self.generation.get() + 1);
        self.timeout.stop();
        self.watch.replace(None);
        if let Some(startup) = self.startup.take() {
            startup.abort();
        }
        // Stopped now, and again by the waiting task once GeoClue answers `Start`.
        if let Some(starting) = self.starting.take() {
            starting.stop();
        }
        self.session.replace(None);
    }

    fn start_geoclue(&self, generation: u64) {
        let bus = match &self.settings.bus {
            Bus::System => None,
            Bus::Connection(c) => Some(c.clone()),
        };
        let (weak, on_fix) = (self.weak.clone(), self.weak.clone());
        let on_fix = move |fix| {
            if let Some(l) = Self::current(&on_fix, generation) {
                l.fixed(fix);
            }
        };
        // `stop()` aborts this while the client is made, cancelling the call in flight.
        let startup = glib::spawn_future_local(async move {
            let client = match connect(bus).await {
                Ok(c) => geoclue::client(&c, on_fix).await,
                Err(e) => Err(e),
            };
            let Some(l) = Self::current(&weak, generation) else { return };
            match client {
                Ok(session) => l.start_session(Rc::new(session), generation),
                Err(e) => l.geoclue_failed(&e),
            }
        });
        self.startup.replace(Some(startup));
    }

    // Not aborted: a `Start` answered after `stop()` must be followed by another `Stop`, which
    // dropping the task's session sends when it's no longer current.
    fn start_session(&self, session: Rc<geoclue::Session>, generation: u64) {
        self.startup.take();
        self.starting.replace(Some(session.clone()));
        let weak = self.weak.clone();
        glib::spawn_future_local(async move {
            let started = session.start().await;
            let Some(l) = Self::current(&weak, generation) else { return };
            l.starting.take();
            match started {
                Ok(()) => drop(l.session.replace(Some(session))),
                Err(e) => l.geoclue_failed(&e),
            }
        });
    }

    fn geoclue_failed(&self, e: &str) {
        log::info!(target: "location", "GeoClue: {e}; using the time zone");
        self.give_up();
    }

    fn fixed(&self, fix: Fix) {
        self.timeout.stop();
        self.geoclue.replace(Some(fix));
        self.decide();
    }

    fn give_up(&self) {
        self.timeout.stop();
        self.gave_up.set(true);
        self.decide();
    }

    fn watch_zone(&self, generation: u64) {
        let weak = self.weak.clone();
        let watch = Watch::new(&self.settings.localtime, move || {
            if let Some(l) = Self::current(&weak, generation) {
                l.read_zone(generation);
            }
        });
        self.watch.replace(watch);
    }

    // Blocking reads on the pool; a read that finishes after a later one started is dropped.
    fn read_zone(&self, generation: u64) {
        let read = self.zone_reads.get() + 1;
        self.zone_reads.set(read);
        let (zone, dir) = (self.settings.zone.clone(), self.settings.tzdata.clone());
        let weak = self.weak.clone();
        glib::spawn_future_local(async move {
            let found = pool::run(move || {
                let (latitude, longitude) = time_zone::coordinates(&dir, &zone()?)?;
                Some(Fix { latitude, longitude, accuracy: None, origin: Origin::TimeZone })
            });
            let found = found.await.ok().flatten();
            let Some(l) = Self::current(&weak, generation) else { return };
            if l.zone_reads.get() == read {
                l.zone.replace(Some(found));
                l.decide();
            }
        });
    }

    // Publishes GeoClue's fix, else the zone's once GeoClue gave up; else nothing yet.
    fn decide(&self) {
        let chosen = match (self.geoclue.borrow().clone(), self.zone.borrow().clone()) {
            (Some(fix), _) => Some(Some(fix)),
            (None, Some(zone)) if self.gave_up.get() => Some(zone),
            _ => None,
        };
        if let Some(snapshot) = chosen {
            self.snapshot.replace(snapshot);
            self.notifier.notify();
        }
    }
}

async fn connect(bus: Option<gio::DBusConnection>) -> Result<gio::DBusConnection, String> {
    match bus {
        Some(c) => Ok(c),
        None => gio::bus_get_future(gio::BusType::System).await.map_err(|e| e.to_string()),
    }
}

impl Source for Locator {
    type Snapshot = Snapshot;
    type Follow = bool;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.notifier.listen(on_change);
    }

    fn follow(&self, follow: bool) {
        match (follow, self.following()) {
            (true, false) => self.start(),
            (false, true) => self.stop(),
            _ => {}
        }
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.borrow().clone()
    }
}

#[cfg(test)]
#[path = "locator_tests.rs"]
mod tests;
