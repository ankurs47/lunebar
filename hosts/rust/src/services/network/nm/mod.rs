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
mod session;
mod waits;

use std::cell::{Cell, RefCell};
use std::collections::BTreeMap;
use std::rc::{Rc, Weak};

use gtk::gio;

use super::convert::Settings;
use super::rates::Rates;
use super::{Backend, Follow, Outcome, Request, Snapshot};
use crate::platform::dbus::{Bus, NameWatch, Object, WatchedProxy};
use crate::services::core::source::{Notifier, Source};
use kinds::Kinds;
use session::Session;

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
    follow: Cell<Follow>,
    active: RefCell<Option<Session>>,
    kinds: Kinds,
    /// Each profile's settings, by path, from `GetSettings`.
    settings: RefCell<BTreeMap<String, Option<Settings>>>,
    snapshot: RefCell<Snapshot>,
    rates: RefCell<Rates>,
    notifier: Notifier,
    /// Whether a refresh is queued on an idle (see `refresh`).
    refresh_queued: Cell<bool>,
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
                follow: Cell::default(),
                active: RefCell::default(),
                settings: RefCell::default(),
                snapshot: RefCell::default(),
                rates: RefCell::default(),
                notifier: Notifier::default(),
                refresh_queued: Cell::new(false),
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

    fn following(&self) -> bool {
        self.active.borrow().is_some()
    }

    /// Runs `f` on the session, if followed.
    fn session<R>(&self, f: impl FnOnce(&Session) -> R) -> Option<R> {
        self.active.borrow().as_ref().map(f)
    }

    /// NetworkManager's root proxy, once made.
    fn root_proxy(&self) -> Option<gio::DBusProxy> {
        self.session(|s| s.root.borrow().as_ref().map(|r| r.proxy().clone())).flatten()
    }

    fn start(&self) {
        self.active.replace(Some(Session::new()));
        for (at, is_root) in [(ROOT, true), (SETTINGS, false)] {
            self.open(at, is_root);
        }
    }

    fn open(&self, at: Object<'static>, is_root: bool) {
        let (bus, weak) = (self.bus.clone(), self.weak.clone());
        self.session(|s| {
            s.opening.spawn(move |cancel| async move {
                let result = WatchedProxy::open(&bus, at, &cancel).await;
                let Some(nm) = weak.upgrade() else { return };
                match result {
                    Ok(proxy) => nm.connected(proxy, is_root),
                    Err(e) => log::warn!(target: "network", "can't reach NetworkManager: {e}"),
                }
            })
        });
    }

    fn connected(&self, proxy: WatchedProxy, is_root: bool) {
        let proxy = proxy.on_properties_changed(refresher(self.weak.clone()));
        self.session(|s| {
            let slot = if is_root { &s.root } else { &s.settings_root };
            slot.replace(Some(proxy));
        });
        self.refresh();
    }

    fn stop(&self) {
        // Dropping the session frees the roots, ends the feeds' timers and readings, and fails
        // the requests waiting at its gate or for an outcome.
        self.active.take();
        self.kinds.all().iter().for_each(|k| k.clear());
        self.settings.borrow_mut().clear();
        self.rates.borrow_mut().reset();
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
        match (follow.any(), self.following()) {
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
        if follow != was {
            self.refresh();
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
    use crate::platform::guard::Task;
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
            let ready = || {
                nm.session(|s| s.root.borrow().is_some() && s.settings_root.borrow().is_some())
                    == Some(true)
            };
            assert!(run_until(ready), "roots for a NetworkManager that isn't running");
            let root = nm.root_proxy().map(|p| p.downgrade());
            let settings = nm
                .session(|s| s.settings_root.borrow().as_ref().map(|r| r.proxy().downgrade()))
                .flatten();

            nm.follow(Follow::default());
            assert!(root.is_some_and(|p| p.upgrade().is_none()), "the root is freed");
            assert!(settings.is_some_and(|p| p.upgrade().is_none()), "the settings root is freed");
            assert!(!nm.following(), "the session is gone");
        });
    }

    #[test]
    fn a_request_fails_when_not_followed_and_when_followed_no_more() {
        on_main_context(|| {
            use futures_util::FutureExt;

            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let nm = NetworkManager::new(Bus::Given(connect(&bus)));
            assert!(matches!(nm.send(Request::Scan).now_or_never(), Some(Err(_))));
            nm.follow(Follow { state: true, ..Follow::default() });
            let waiting = nm.send(Request::Scan);
            nm.follow(Follow::default());
            assert!(matches!(waiting.now_or_never(), Some(Err(_))), "failed, not left waiting");
        });
    }

    #[test]
    fn a_burst_of_refreshes_queues_one_reconcile() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let nm = NetworkManager::new(Bus::Given(connect(&bus)));
            let notified = Rc::new(Cell::new(0));
            let count = notified.clone();
            nm.listen(Rc::new(move || count.set(count.get() + 1)));
            nm.follow(Follow { state: true, ..Follow::default() });
            assert!(run_until(|| nm.root_proxy().is_some()), "no root proxy");
            run_until(|| !nm.refresh_queued.get());
            notified.set(0);
            (0..5).for_each(|_| nm.refresh());
            assert!(nm.refresh_queued.get());
            assert!(run_until(|| !nm.refresh_queued.get()));
            assert_eq!(notified.get(), 1, "one reconcile for five refreshes");
        });
    }

    #[test]
    fn dropping_with_a_refresh_queued_frees_it() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let nm = NetworkManager::new(Bus::Given(connect(&bus)));
            nm.refresh();
            let weak = Rc::downgrade(&nm);
            drop(nm);
            assert!(weak.upgrade().is_none(), "the queued idle holds no strong reference");
            crate::testing::turn();
        });
    }

    #[test]
    fn stopping_the_rates_feed_abandons_the_reading_in_flight() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let nm = NetworkManager::new(Bus::Given(connect(&bus)));
            nm.follow(Follow { state: true, ..Follow::default() });
            let held = Rc::new(());
            let alive = Rc::downgrade(&held);
            let reading = Task::spawn(|_| async move {
                let _held = held;
                std::future::pending::<()>().await;
            });
            nm.session(|s| s.rates_read.replace(Some(reading)));
            nm.follow_rates(false);
            assert!(alive.upgrade().is_none(), "the reading in flight is dropped, so can't land");
        });
    }
}
