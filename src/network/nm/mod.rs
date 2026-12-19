// The NetworkManager backend, on gio's proxies. NetworkManager's name is watched from the start, for
// `available`. While followed it keeps a proxy for NetworkManager and one for its settings, and
// reconciles the rest on every change (reconcile.rs): the model built from the cached properties
// says which devices, active connections, IPv4 configs, access points and profiles to follow
// (`Kinds`), and what the snapshot is. The networks feed adds every access point and a scan every
// 10 s; the rates feed reads the primary link's counters each second (feeds.rs). Stopping drops
// every proxy and keeps the snapshot.
mod feeds;
mod kinds;
mod reconcile;
mod requests;
mod waits;

use std::cell::{Cell, RefCell};
use std::collections::BTreeMap;
use std::rc::{Rc, Weak};

use gtk::glib;

use super::convert::Settings;
use super::rates::Rates;
use super::{Backend, Follow, Outcome, Request, Snapshot};
use crate::dbus::{Bus, NameWatch, Object, WatchedProxy};
use crate::guard::{Task, Timer};
use crate::source::{Notifier, ReadyGate, Source};
use kinds::Kinds;
use waits::Waits;

// How long a request waits for the model to load.
const READY_WITHIN: std::time::Duration = std::time::Duration::from_secs(5);
const NAME: &str = "org.freedesktop.NetworkManager";
const ROOT: Object<'static> =
    Object { name: NAME, path: "/org/freedesktop/NetworkManager", iface: NAME };
const SETTINGS: Object<'static> = Object {
    name: NAME,
    path: "/org/freedesktop/NetworkManager/Settings",
    iface: "org.freedesktop.NetworkManager.Settings",
};

pub struct NetworkManager {
    bus: Bus,
    watch: RefCell<Option<NameWatch>>,
    running: Cell<bool>,
    follow: Cell<Follow>,
    root: RefCell<Option<WatchedProxy>>,
    settings_root: RefCell<Option<WatchedProxy>>,
    /// Making the two roots; stopping abandons them.
    opening: RefCell<Vec<Task>>,
    kinds: Kinds,
    /// Each profile's settings, by path, from `GetSettings`.
    settings: RefCell<BTreeMap<String, Option<Settings>>>,
    /// The first round has loaded (`loaded`); requests wait for it.
    /// Open once the model is loaded: requests wait for it.
    ready: ReadyGate,
    snapshot: RefCell<Snapshot>,
    rates: RefCell<Rates>,
    scan_timer: Timer,
    /// The networks feed started and hasn't scanned yet.
    first_scan: Cell<bool>,
    rates_timer: Timer,
    /// The counters being read, until the reading ends; stopping the feed abandons it.
    rates_read: RefCell<Option<Task>>,
    waits: Waits,
    notifier: Notifier,
    weak: Weak<NetworkManager>,
}

impl NetworkManager {
    pub fn new(bus: Bus) -> Rc<Self> {
        let nm = Rc::new_cyclic(|weak: &Weak<Self>| {
            let refresh: Rc<dyn Fn()> = Rc::new(refresher(weak.clone()));
            Self {
                kinds: Kinds::new(&bus, &refresh, Rc::new(profile_hook(weak.clone()))),
                bus,
                watch: RefCell::default(),
                running: Cell::default(),
                follow: Cell::default(),
                root: RefCell::default(),
                settings_root: RefCell::default(),
                opening: RefCell::default(),
                settings: RefCell::default(),
                ready: ReadyGate::new(READY_WITHIN, "NetworkManager isn't running"),
                snapshot: RefCell::default(),
                rates: RefCell::default(),
                scan_timer: Timer::default(),
                first_scan: Cell::default(),
                rates_timer: Timer::default(),
                rates_read: RefCell::default(),
                waits: Waits::default(),
                notifier: Notifier::default(),
                weak: weak.clone(),
            }
        });
        nm.watch_name();
        nm
    }

    // `available` is NetworkManager owning its name, watched for the backend's life.
    fn watch_name(&self) {
        let weak = self.weak.clone();
        let watch = NameWatch::on_bus(&self.bus, NAME, move |owner| {
            if let Some(nm) = weak.upgrade() {
                nm.snapshot.borrow_mut().available = owner.is_some();
                nm.notifier.notify();
            }
        });
        self.watch.replace(Some(watch));
    }

    fn start(&self) {
        self.running.set(true);
        let tasks = [(ROOT, true), (SETTINGS, false)].map(|(at, is_root)| self.open(at, is_root));
        self.opening.replace(tasks.into());
    }

    fn open(&self, at: Object<'static>, is_root: bool) -> Task {
        let (bus, weak) = (self.bus.clone(), self.weak.clone());
        Task::spawn(|cancel| async move {
            let result = WatchedProxy::open(&bus, at, &cancel).await;
            let Some(nm) = weak.upgrade() else { return };
            match result {
                Ok(proxy) => nm.connected(proxy, is_root),
                Err(e) => log::warn!(target: "network", "can't reach NetworkManager: {e}"),
            }
        })
    }

    fn connected(&self, proxy: WatchedProxy, is_root: bool) {
        let proxy = proxy.on_properties_changed(refresher(self.weak.clone()));
        let slot = if is_root { &self.root } else { &self.settings_root };
        slot.replace(Some(proxy));
        self.refresh();
    }

    fn stop(&self) {
        self.running.set(false);
        self.opening.take();
        self.root.replace(None);
        self.rates_read.take();
        self.settings_root.replace(None);
        self.kinds.all().iter().for_each(|k| k.clear());
        self.settings.borrow_mut().clear();
        self.follow_rates(false);
        self.ready.close("stopped following NetworkManager");
        self.waits.fail_all("stopped following NetworkManager");
    }
}

fn refresher(weak: Weak<NetworkManager>) -> impl Fn() + 'static {
    move || {
        if let Some(nm) = weak.upgrade() {
            nm.refresh();
        }
    }
}

// A new profile proxy: fetch its settings now and whenever NetworkManager says they changed.
fn profile_hook(
    weak: Weak<NetworkManager>,
) -> impl Fn(&str, WatchedProxy) -> WatchedProxy + 'static {
    move |path, watched| {
        requests::fetch_settings(&weak, path, watched.proxy());
        let (weak, path) = (weak.clone(), path.to_owned());
        watched.on_signal(move |signal, _| {
            let Some(nm) = weak.upgrade().filter(|_| signal == "Updated") else { return };
            if let Some(proxy) = nm.kinds.profiles.get(&path) {
                requests::fetch_settings(&nm.weak, &path, &proxy);
            }
        })
    }
}

impl Source for NetworkManager {
    type Snapshot = Snapshot;
    type Follow = Follow;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.notifier.listen(on_change);
    }

    fn follow(&self, follow: Follow) {
        let was = self.follow.replace(follow);
        match (follow.any(), self.running.get()) {
            (true, false) => self.start(),
            (false, true) => self.stop(),
            _ => {}
        }
        if follow.networks != was.networks {
            self.follow_networks(follow.networks);
        }
        if follow.rates != was.rates {
            self.follow_rates(follow.rates);
        }
        // From idle: `follow` runs inside a reader's lease, and a snapshot published there would
        // land in the middle of that reader's computation.
        if follow != was {
            let weak = self.weak.clone();
            glib::idle_add_local_once(move || refresher(weak)());
        }
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.borrow().clone()
    }
}

impl Backend for NetworkManager {
    fn send(&self, request: Request) -> Outcome {
        requests::send(self.weak.clone(), request)
    }
}

#[cfg(test)]
mod tests {
    use gtk::glib::prelude::*;

    use super::*;
    use crate::fakes::bus::PrivateBus;
    use crate::testing::{connect, on_main_context, run_until};

    #[test]
    fn stopping_frees_the_roots_and_what_was_being_made() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let nm = NetworkManager::new(Bus::Given(connect(&bus)));
            nm.follow(Follow { state: true, ..Follow::default() });
            let ready = || nm.root.borrow().is_some() && nm.settings_root.borrow().is_some();
            assert!(run_until(ready), "roots for a NetworkManager that isn't running");
            let root = nm.root.borrow().as_ref().map(|r| r.proxy().downgrade());
            let settings = nm.settings_root.borrow().as_ref().map(|r| r.proxy().downgrade());

            nm.follow(Follow::default());
            assert!(root.is_some_and(|p| p.upgrade().is_none()), "the root is freed");
            assert!(settings.is_some_and(|p| p.upgrade().is_none()), "the settings root is freed");
            assert!(nm.opening.borrow().is_empty());
        });
    }

    #[test]
    fn stopping_the_rates_feed_abandons_the_reading_in_flight() {
        on_main_context(|| {
            let nm = NetworkManager::new(Bus::System);
            let held = Rc::new(());
            let alive = Rc::downgrade(&held);
            let reading = Task::spawn(|_| async move {
                let _held = held;
                std::future::pending::<()>().await;
            });
            nm.rates_read.replace(Some(reading));
            nm.follow_rates(false);
            assert!(alive.upgrade().is_none(), "the reading in flight is dropped, so can't land");
        });
    }
}
