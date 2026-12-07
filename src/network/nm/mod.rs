// The NetworkManager backend, on gio's proxies. NetworkManager's name is watched from the start, for
// `available`. While followed it keeps a proxy for NetworkManager and one for its settings, and
// reconciles the rest on every change (reconcile.rs): the model built from the cached properties
// says which devices, active connections, IPv4 configs, access points and profiles to follow
// (`Kinds`), and what the snapshot is. The networks feed adds every access point and a scan every
// 10 s; the rates feed reads the primary link's counters each second (feeds.rs). Stopping drops
// every proxy and keeps the snapshot.
mod feeds;
mod kinds;
mod objects;
mod reconcile;
mod requests;
mod waits;

use std::cell::{Cell, RefCell};
use std::collections::BTreeMap;
use std::rc::{Rc, Weak};

use gtk::{gio, glib};

use super::convert::Settings;
use super::rates::Rates;
use super::{Backend, Follow, Outcome, Request, Snapshot};
use crate::dbus;
use kinds::Kinds;
use waits::Waits;

const NAME: &str = "org.freedesktop.NetworkManager";
const PATH: &str = "/org/freedesktop/NetworkManager";
const SETTINGS_PATH: &str = "/org/freedesktop/NetworkManager/Settings";
const SETTINGS: &str = "org.freedesktop.NetworkManager.Settings";

pub struct NetworkManager {
    watch: RefCell<Option<gio::WatcherId>>,
    running: Cell<bool>,
    generation: Cell<u64>,
    follow: Cell<Follow>,
    root: RefCell<Option<gio::DBusProxy>>,
    settings_root: RefCell<Option<gio::DBusProxy>>,
    kinds: Kinds,
    /// Each profile's settings, by path, from `GetSettings`.
    settings: RefCell<BTreeMap<String, Option<Settings>>>,
    /// The first round has loaded (`loaded`); requests wait for it.
    settled: Cell<bool>,
    snapshot: RefCell<Snapshot>,
    rates: RefCell<Rates>,
    scan_timer: RefCell<Option<glib::SourceId>>,
    /// The networks feed started and hasn't scanned yet.
    first_scan: Cell<bool>,
    rates_timer: RefCell<Option<glib::SourceId>>,
    waits: Waits,
    on_change: RefCell<Option<Rc<dyn Fn()>>>,
    weak: Weak<NetworkManager>,
}

impl NetworkManager {
    pub fn new() -> Rc<Self> {
        let nm = Rc::new_cyclic(|weak: &Weak<Self>| {
            let refresh: Rc<dyn Fn()> = Rc::new(refresher(weak.clone()));
            Self {
                watch: RefCell::default(),
                running: Cell::default(),
                generation: Cell::default(),
                follow: Cell::default(),
                root: RefCell::default(),
                settings_root: RefCell::default(),
                kinds: Kinds::new(&refresh, Rc::new(profile_hook(weak.clone()))),
                settings: RefCell::default(),
                settled: Cell::default(),
                snapshot: RefCell::default(),
                rates: RefCell::default(),
                scan_timer: RefCell::default(),
                first_scan: Cell::default(),
                rates_timer: RefCell::default(),
                waits: Waits::default(),
                on_change: RefCell::default(),
                weak: weak.clone(),
            }
        });
        nm.watch_name();
        nm
    }

    // `available` is NetworkManager owning its name, watched for the backend's life.
    fn watch_name(&self) {
        let seen = |weak: Weak<Self>, owned: bool| {
            move || {
                if let Some(nm) = weak.upgrade() {
                    nm.snapshot.borrow_mut().available = owned;
                    nm.changed();
                }
            }
        };
        let (appeared, vanished) = (seen(self.weak.clone(), true), seen(self.weak.clone(), false));
        let id = gio::bus_watch_name(
            gio::BusType::System,
            NAME,
            gio::BusNameWatcherFlags::NONE,
            move |_, _, _| appeared(),
            move |_, _| vanished(),
        );
        self.watch.replace(Some(id));
    }

    fn start(&self) {
        self.running.set(true);
        let generation = self.generation.get();
        for (path, iface) in [(PATH, NAME), (SETTINGS_PATH, SETTINGS)] {
            let weak = self.weak.clone();
            dbus::system_proxy(NAME, path, iface, move |result| {
                let Some(nm) = weak.upgrade().filter(|n| n.generation.get() == generation) else {
                    return;
                };
                match result {
                    Ok(proxy) => nm.connected(proxy, iface == NAME),
                    Err(e) => log::warn!(target: "network", "can't reach the system bus: {e}"),
                }
            });
        }
    }

    fn connected(&self, proxy: gio::DBusProxy, is_root: bool) {
        dbus::on_properties_changed(&proxy, refresher(self.weak.clone()));
        let slot = if is_root { &self.root } else { &self.settings_root };
        slot.replace(Some(proxy));
        self.refresh();
    }

    fn stop(&self) {
        self.running.set(false);
        self.settled.set(false);
        self.generation.set(self.generation.get() + 1);
        self.root.replace(None);
        self.settings_root.replace(None);
        self.kinds.all().iter().for_each(|k| k.clear());
        self.settings.borrow_mut().clear();
        self.rates.borrow_mut().reset();
        self.waits.fail_all("stopped following NetworkManager");
    }

    fn changed(&self) {
        let on_change = self.on_change.borrow().clone();
        if let Some(f) = on_change {
            f();
        }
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
fn profile_hook(weak: Weak<NetworkManager>) -> impl Fn(&str, &gio::DBusProxy) + 'static {
    move |path, proxy| {
        requests::fetch_settings(&weak, path, proxy);
        let (weak, path) = (weak.clone(), path.to_owned());
        dbus::on_signal(proxy, move |signal, _| {
            let Some(nm) = weak.upgrade().filter(|_| signal == "Updated") else { return };
            if let Some(proxy) = nm.kinds.profiles.get(&path) {
                requests::fetch_settings(&nm.weak, &path, &proxy);
            }
        });
    }
}

impl Backend for NetworkManager {
    fn listen(&self, on_change: Rc<dyn Fn()>) {
        *self.on_change.borrow_mut() = Some(on_change);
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

    fn send(&self, request: Request) -> Outcome {
        requests::send(self.weak.clone(), request)
    }
}

impl Drop for NetworkManager {
    fn drop(&mut self) {
        if let Some(id) = self.watch.get_mut().take() {
            gio::bus_unwatch_name(id);
        }
        for timer in [self.scan_timer.get_mut(), self.rates_timer.get_mut()] {
            if let Some(source) = timer.take() {
                source.remove();
            }
        }
    }
}
