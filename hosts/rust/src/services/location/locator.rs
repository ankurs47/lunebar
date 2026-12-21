// The location backend (services.md, `svc.location`): while followed, a GeoClue client and the
// time zone's city, read again when `/etc/localtime` changes. GeoClue's fix wins; the time zone
// answers once GeoClue has failed, refused, or not fixed within the timeout. Until one of them
// answers nothing is published, so the fields stay pending. Stopping stops the client and keeps
// the snapshot; what was in flight is abandoned.
use std::cell::{Cell, RefCell};
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::sync::Arc;
use std::time::Duration;

use gtk::glib;

use super::time_zone::{self, Watch};
use super::{Fix, Origin, Snapshot, geoclue};
use crate::platform::dbus::Bus;
use crate::platform::guard::{Task, Timer};
use crate::platform::io::pool;
use crate::services::core::source::{Source, State};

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

/// What exists only while followed: dropping it stops the client, the zone's watch and what is
/// being made or read. A task that outlives it holds a `Weak` to it, which no longer upgrades.
#[derive(Default)]
struct Session {
    /// How long GeoClue has for its first fix.
    timeout: Timer,
    watch: RefCell<Option<Watch>>,
    /// Making the client, until it's asked to start.
    startup: RefCell<Option<Task>>,
    /// The client while its `Start` is in flight, shared with the task waiting for it.
    starting: RefCell<Option<Rc<geoclue::Client>>>,
    /// The client, once started.
    client: RefCell<Option<Rc<geoclue::Client>>>,
    /// The latest read of the zone: a newer read abandons an older one.
    zone_read: RefCell<Option<Task>>,
    geoclue: RefCell<Option<Fix>>,
    gave_up: Cell<bool>,
    /// `None` until the first read; then the zone's city, if it has one.
    zone: RefCell<Option<Snapshot>>,
}

impl Drop for Session {
    fn drop(&mut self) {
        // The client whose `Start` is in flight is also held by the task waiting for it, so it is
        // stopped now, and again by that task once GeoClue answers.
        self.starting.take().iter().for_each(|client| client.stop());
    }
}

pub struct Locator {
    settings: Settings,
    active: RefCell<Option<Rc<Session>>>,
    snapshot: State<Snapshot>,
    weak: Weak<Locator>,
}

impl Locator {
    pub fn new(settings: Settings) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            settings,
            active: RefCell::default(),
            snapshot: State::default(),
            weak: weak.clone(),
        })
    }

    fn following(&self) -> bool {
        self.active.borrow().is_some()
    }

    // The locator and the start `active` belongs to, if that start is still going.
    fn current(weak: &Weak<Self>, active: &Weak<Session>) -> Option<(Rc<Self>, Rc<Session>)> {
        // A stopped or replaced start is dropped, so its `Weak` no longer upgrades.
        Some((weak.upgrade()?, active.upgrade()?))
    }

    fn start(&self) {
        let active = Rc::new(Session::default());
        self.active.replace(Some(active.clone()));
        let (weak, mine) = (self.weak.clone(), Rc::downgrade(&active));
        active.timeout.once(self.settings.timeout, move || {
            if let Some((l, a)) = Self::current(&weak, &mine) {
                log::info!(target: "location", "no fix from GeoClue yet; using the time zone");
                l.give_up(&a);
            }
        });
        self.watch_zone(&active);
        self.read_zone(&active);
        self.start_geoclue(&active);
    }

    fn stop(&self) {
        // Dropping the start stops the client and abandons what was in flight.
        self.active.take();
    }

    fn start_geoclue(&self, active: &Rc<Session>) {
        let connecting = self.settings.bus.connect();
        let (weak, mine) = (self.weak.clone(), Rc::downgrade(active));
        let on_fix = {
            let (weak, mine) = (weak.clone(), mine.clone());
            move |fix| {
                if let Some((l, a)) = Self::current(&weak, &mine) {
                    l.fixed(&a, fix);
                }
            }
        };
        // Dropping the start aborts this while the client is made, cancelling the call in flight.
        let startup = Task::spawn(|_| async move {
            let client = match connecting.await {
                Ok(c) => geoclue::client(&c, on_fix).await,
                Err(e) => Err(e.to_string()),
            };
            let Some((l, a)) = Self::current(&weak, &mine) else { return };
            match client {
                Ok(client) => l.start_client(&a, Rc::new(client)),
                Err(e) => l.geoclue_failed(&a, &e),
            }
        });
        active.startup.replace(Some(startup));
    }

    // Not aborted: a `Start` answered after `stop()` must be followed by another `Stop`, which
    // dropping the task's client sends when its start is no longer current.
    fn start_client(&self, active: &Rc<Session>, client: Rc<geoclue::Client>) {
        // Done making the client: let go of the task, which is the caller.
        active.startup.take().into_iter().for_each(Task::detach);
        active.starting.replace(Some(client.clone()));
        let (weak, mine) = (self.weak.clone(), Rc::downgrade(active));
        glib::spawn_future_local(async move {
            let started = client.start().await;
            let Some((l, a)) = Self::current(&weak, &mine) else { return };
            a.starting.take();
            match started {
                Ok(()) => drop(a.client.replace(Some(client))),
                Err(e) => l.geoclue_failed(&a, &e),
            }
        });
    }

    fn geoclue_failed(&self, active: &Session, e: &str) {
        log::info!(target: "location", "GeoClue: {e}; using the time zone");
        self.give_up(active);
    }

    fn fixed(&self, active: &Session, fix: Fix) {
        active.timeout.stop();
        active.geoclue.replace(Some(fix));
        self.decide(active);
    }

    fn give_up(&self, active: &Session) {
        active.timeout.stop();
        active.gave_up.set(true);
        self.decide(active);
    }

    fn watch_zone(&self, active: &Rc<Session>) {
        let (weak, mine) = (self.weak.clone(), Rc::downgrade(active));
        let watch = Watch::new(&self.settings.localtime, move || {
            if let Some((l, a)) = Self::current(&weak, &mine) {
                l.read_zone(&a);
            }
        });
        active.watch.replace(watch);
    }

    // A blocking read on the pool; one that a later read overtakes is abandoned.
    fn read_zone(&self, active: &Rc<Session>) {
        let (zone, dir) = (self.settings.zone.clone(), self.settings.tzdata.clone());
        let (weak, mine) = (self.weak.clone(), Rc::downgrade(active));
        let read = Task::spawn(|_| async move {
            let found = pool::run(move || {
                let (latitude, longitude) = time_zone::coordinates(&dir, &zone()?)?;
                Some(Fix { latitude, longitude, accuracy: None, origin: Origin::TimeZone })
            });
            let found = found.await.ok().flatten();
            let Some((l, a)) = Self::current(&weak, &mine) else { return };
            a.zone.replace(Some(found));
            l.decide(&a);
        });
        active.zone_read.replace(Some(read));
    }

    // Publishes GeoClue's fix, else the zone's once GeoClue gave up; else nothing yet. Nothing is
    // told when it is what was published.
    fn decide(&self, active: &Session) {
        let chosen = match (active.geoclue.borrow().clone(), active.zone.borrow().clone()) {
            (Some(fix), _) => Some(Some(fix)),
            (None, Some(zone)) if active.gave_up.get() => Some(zone),
            _ => None,
        };
        if let Some(snapshot) = chosen {
            self.snapshot.set(snapshot);
        }
    }
}

impl Source for Locator {
    type Snapshot = Snapshot;
    type Follow = bool;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.snapshot.listen(on_change);
    }

    fn follow(&self, follow: bool) {
        match (follow, self.following()) {
            (true, false) => self.start(),
            (false, true) => self.stop(),
            _ => {}
        }
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.get()
    }
}

#[cfg(test)]
#[path = "locator_tests.rs"]
mod tests;
