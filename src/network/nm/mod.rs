// The NetworkManager backend, on gio's proxies. NetworkManager's name is watched from the start, for
// `available`. While followed it keeps a proxy for NetworkManager and one for its settings, and
// reconciles the rest on every change: the model built from the cached properties says which
// devices, active connections, IPv4 configs, access points and profiles to follow (`Objects`), and
// what the snapshot is. The networks feed adds every access point and a scan every 10 s; the rates
// feed reads the primary link's counters each second. Stopping drops every proxy and keeps the
// snapshot.
mod objects;
mod requests;
mod waits;

use std::cell::{Cell, RefCell};
use std::collections::BTreeMap;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::convert::{self, Model, Settings};
use super::rates::{self, Rates};
use super::{Backend, Follow, Outcome, Request, Snapshot};
use crate::dbus;
use objects::Objects;
use waits::Waits;

const NAME: &str = "org.freedesktop.NetworkManager";
const PATH: &str = "/org/freedesktop/NetworkManager";
const SETTINGS_PATH: &str = "/org/freedesktop/NetworkManager/Settings";
const SETTINGS: &str = "org.freedesktop.NetworkManager.Settings";
const SCAN_EVERY: Duration = Duration::from_secs(10);
const RATES_EVERY: Duration = Duration::from_secs(1);

/// One kind of object per interface.
struct Kinds {
    devices: Rc<Objects>,
    wireless: Rc<Objects>,
    active: Rc<Objects>,
    ip4: Rc<Objects>,
    access_points: Rc<Objects>,
    profiles: Rc<Objects>,
}

impl Kinds {
    fn all(&self) -> [&Rc<Objects>; 6] {
        [
            &self.devices,
            &self.wireless,
            &self.active,
            &self.ip4,
            &self.access_points,
            &self.profiles,
        ]
    }
}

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
            let objects = |iface| Objects::new(iface, refresh.clone());
            let on_profile: objects::Hook = Rc::new(profile_hook(weak.clone()));
            Self {
                watch: RefCell::default(),
                running: Cell::default(),
                generation: Cell::default(),
                follow: Cell::default(),
                root: RefCell::default(),
                settings_root: RefCell::default(),
                kinds: Kinds {
                    devices: objects("org.freedesktop.NetworkManager.Device"),
                    wireless: objects("org.freedesktop.NetworkManager.Device.Wireless"),
                    active: objects("org.freedesktop.NetworkManager.Connection.Active"),
                    ip4: objects("org.freedesktop.NetworkManager.IP4Config"),
                    access_points: objects("org.freedesktop.NetworkManager.AccessPoint"),
                    profiles: Objects::with_hook(
                        "org.freedesktop.NetworkManager.Settings.Connection",
                        refresh.clone(),
                        Some(on_profile),
                    ),
                },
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

    /// Whether the first round has loaded: both roots, every object asked for, and every
    /// profile's settings, so a request sees the devices and profiles there are.
    fn loaded(&self) -> bool {
        let roots = self.root.borrow().is_some() && self.settings_root.borrow().is_some();
        let profiles = self.kinds.profiles.paths();
        let settings = self.settings.borrow();
        roots
            && self.kinds.all().iter().all(|k| k.settled())
            && profiles.iter().all(|p| settings.contains_key(p))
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

    /// The model the cached properties make.
    fn model(&self) -> Model {
        let root = self.root.borrow().as_ref().map(objects::props).unwrap_or_default();
        let profiles = self.kinds.profiles.paths();
        let settings = self.settings.borrow();
        Model {
            available: self.root.borrow().as_ref().is_some_and(|r| r.name_owner().is_some()),
            root,
            devices: self.kinds.devices.props(),
            wireless: self.kinds.wireless.props(),
            active: self.kinds.active.props(),
            ip4: self.kinds.ip4.props(),
            access_points: self.kinds.access_points.props(),
            profiles: settings
                .iter()
                .filter(|(p, _)| profiles.contains(*p))
                .filter_map(|(p, s)| Some((p.clone(), s.clone()?)))
                .collect(),
        }
    }

    // Follows what the model names, then publishes what it makes. New proxies call back here.
    fn refresh(&self) {
        if self.root.borrow().is_none() {
            return;
        }
        let model = self.model();
        self.sync(&model);
        self.scan_if_due();
        let mut next = convert::snapshot(&model);
        if model.available {
            let last = self.snapshot.borrow();
            (next.rx_rate, next.tx_rate) = (last.rx_rate, last.tx_rate);
            // The networks are kept while the feed is stopped, which follows only the active one.
            if !self.follow.get().networks {
                next.networks = last.networks.clone();
            }
        }
        self.snapshot.replace(next);
        if !self.settled.get() && self.loaded() {
            self.settled.set(true);
            self.waits.connected();
        }
        self.waits.check(&model);
        self.changed();
    }

    fn sync(&self, model: &Model) {
        let wanted = convert::wanted(model, self.follow.get().networks);
        let k = &self.kinds;
        k.devices.sync(&wanted.devices);
        k.wireless.sync(&wanted.wireless);
        k.active.sync(&wanted.active);
        k.ip4.sync(&wanted.ip4);
        k.access_points.sync(&wanted.access_points);
        let profiles = self.settings_root.borrow().as_ref().map(|s| {
            convert::get::<Vec<glib::variant::ObjectPath>>(&objects::props(s), "Connections")
                .unwrap_or_default()
                .into_iter()
                .map(|p| p.as_str().to_owned())
                .collect()
        });
        let profiles = profiles.unwrap_or_default();
        k.profiles.sync(&profiles);
        self.settings.borrow_mut().retain(|path, _| profiles.contains(path));
    }

    fn changed(&self) {
        let on_change = self.on_change.borrow().clone();
        if let Some(f) = on_change {
            f();
        }
    }

    // A scan now and every 10 s while the networks feed runs.
    fn follow_networks(&self, on: bool) {
        stop_timer(&self.scan_timer);
        // The first scan goes once the Wi-Fi devices are followed (refresh), which may be later.
        self.first_scan.set(on);
        self.scan_if_due();
        if on {
            let weak = self.weak.clone();
            self.scan_timer
                .replace(Some(every(SCAN_EVERY, move || requests::request_scans(&weak))));
        }
    }

    fn scan_if_due(&self) {
        if self.first_scan.get() && !self.kinds.wireless.paths().is_empty() {
            self.first_scan.set(false);
            requests::request_scans(&self.weak);
        }
    }

    // A reading now, for a baseline, and each second while the rates feed runs; stopped, the
    // counting starts over, so a reopened dropdown doesn't average over the time it was closed.
    fn follow_rates(&self, on: bool) {
        stop_timer(&self.rates_timer);
        self.rates.borrow_mut().reset();
        if on {
            count_rates(&self.weak);
            let weak = self.weak.clone();
            self.rates_timer.replace(Some(every(RATES_EVERY, move || count_rates(&weak))));
        }
    }
}

fn every(period: Duration, f: impl Fn() + 'static) -> glib::SourceId {
    glib::timeout_add_local(period, move || {
        f();
        glib::ControlFlow::Continue
    })
}

fn stop_timer(timer: &RefCell<Option<glib::SourceId>>) {
    if let Some(source) = timer.borrow_mut().take() {
        source.remove();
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

// One reading of the primary link's counters, on the pool; the rates change when it's back.
fn count_rates(weak: &Weak<NetworkManager>) {
    let Some(nm) = weak.upgrade() else { return };
    let device = {
        let s = nm.snapshot.borrow();
        s.links.iter().find(|l| Some(&l.id) == s.primary.as_ref()).and_then(|l| l.device.clone())
    };
    let Some(device) = device else {
        nm.rates.borrow_mut().reset();
        return set_rates(&nm, None);
    };
    let (weak, generation) = (weak.clone(), nm.generation.get());
    glib::spawn_future_local(async move {
        let counters = rates::read(device.clone()).await;
        let current =
            |n: &Rc<NetworkManager>| n.generation.get() == generation && n.follow.get().rates;
        let Some(nm) = weak.upgrade().filter(current) else { return };
        let next = counters.and_then(|c| nm.rates.borrow_mut().next(&device, c));
        if counters.is_none() || next.is_some() {
            set_rates(&nm, next);
        }
    });
}

fn set_rates(nm: &NetworkManager, rates: Option<(f64, f64)>) {
    let (rx, tx) = rates.unwrap_or((f64::NAN, f64::NAN));
    {
        let mut s = nm.snapshot.borrow_mut();
        if rates.is_none() && s.rx_rate.is_nan() && s.tx_rate.is_nan() {
            return;
        }
        (s.rx_rate, s.tx_rate) = (rx, tx);
    }
    nm.changed();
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
