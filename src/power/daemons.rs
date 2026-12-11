// The D-Bus power backend: logind's name watched from the start, and while followed, logind's
// permissions asked once and a proxy for power-profiles-daemon on gio's cached properties. A profile set before the proxy is ready waits
// for it (the newest only), up to the call timeout. Stopping drops the proxy and keeps the profile
// fields; replies for an older start are ignored. Staying awake is the Wayland inhibitor's,
// followed or not.
use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::gio::prelude::*;
use gtk::glib::variant::ToVariant;
use gtk::{gio, glib};

use super::inhibitor::Inhibitor;
use super::{Action, Backend, Outcome, Snapshot, logind, profiles};
use crate::dbus::{self, NameWatch};
use crate::guard::Timer;
use crate::source::{Notifier, Source};

const LOGIND: &str = "org.freedesktop.login1";
const PROFILES: &str = "org.freedesktop.UPower.PowerProfiles";
const PROFILES_PATH: &str = "/org/freedesktop/UPower/PowerProfiles";

type Done = Box<dyn FnOnce(bool)>;

pub struct Daemons {
    watch: RefCell<Option<NameWatch>>,
    generation: Cell<u64>,
    proxy: RefCell<Option<gio::DBusProxy>>,
    snapshot: RefCell<Snapshot>,
    /// The profile asked for while connecting, until `wait_timeout`.
    waiting: RefCell<Option<(String, Done)>>,
    wait_timeout: Timer,
    inhibitor: Rc<Inhibitor>,
    notifier: Rc<Notifier>,
    weak: Weak<Daemons>,
}

impl Daemons {
    pub fn new() -> Rc<Self> {
        let notifier = Rc::new(Notifier::default());
        let inhibitor = Inhibitor::new({
            let notifier = Rc::downgrade(&notifier);
            move || notifier.upgrade().iter().for_each(|n| n.notify())
        });
        let daemons = Rc::new_cyclic(|weak| Self {
            watch: RefCell::default(),
            generation: Cell::default(),
            proxy: RefCell::default(),
            snapshot: RefCell::default(),
            waiting: RefCell::default(),
            wait_timeout: Timer::default(),
            inhibitor,
            notifier,
            weak: weak.clone(),
        });
        daemons.watch_logind();
        daemons
    }

    fn watch_logind(&self) {
        let weak = self.weak.clone();
        let watch = NameWatch::on_bus(gio::BusType::System, LOGIND, move |owner| {
            if let Some(d) = weak.upgrade() {
                d.snapshot.borrow_mut().logind = owner.is_some();
                d.notifier.notify();
            }
        });
        self.watch.replace(Some(watch));
    }

    // Generations are odd while followed; a reply for another generation no longer counts.
    fn following(&self) -> bool {
        self.generation.get() % 2 == 1
    }

    fn start(&self) {
        let generation = self.generation.get() + 1;
        self.generation.set(generation);
        self.ask_logind(generation);
        let weak = self.weak.clone();
        dbus::system_proxy(PROFILES, PROFILES_PATH, PROFILES, move |result| {
            let Some(d) = weak.upgrade().filter(|d| d.generation.get() == generation) else {
                return;
            };
            match result {
                Ok(proxy) => d.connected(proxy),
                Err(e) => {
                    log::warn!(target: "power", "can't reach the system bus: {e}");
                    d.give_up_waiting();
                }
            }
        });
    }

    fn ask_logind(&self, generation: u64) {
        let weak = self.weak.clone();
        glib::spawn_future_local(async move {
            let can = logind::can().await;
            let Some(d) = weak.upgrade().filter(|d| d.generation.get() == generation) else {
                return;
            };
            d.snapshot.borrow_mut().can = can;
            d.notifier.notify();
        });
    }

    fn stop(&self) {
        self.generation.set(self.generation.get() + 1);
        self.proxy.replace(None);
        self.give_up_waiting();
    }

    fn connected(&self, proxy: gio::DBusProxy) {
        let weak = self.weak.clone();
        dbus::on_properties_changed(&proxy, move || {
            if let Some(d) = weak.upgrade() {
                d.refresh();
            }
        });
        self.proxy.replace(Some(proxy));
        self.refresh();
        self.wait_timeout.stop();
        if let Some((profile, done)) = self.waiting.take() {
            self.send(&profile, done);
        }
    }

    fn refresh(&self) {
        let Some(proxy) = self.proxy.borrow().clone() else { return };
        let (profile, profiles, degraded) = profiles::read(|name: &str| dbus::cached(&proxy, name));
        {
            let mut s = self.snapshot.borrow_mut();
            (s.profile, s.profiles, s.degraded) = (profile, profiles, degraded);
        }
        self.notifier.notify();
    }

    fn send(&self, profile: &str, done: Done) {
        let Some(proxy) = self.proxy.borrow().clone().filter(|p| p.name_owner().is_some()) else {
            return done(false);
        };
        let profile = profile.to_variant();
        glib::spawn_future_local(async move {
            let result = dbus::set_property(&proxy, "ActiveProfile", profile).await;
            if let Err(e) = &result {
                let e = dbus::readable(e);
                log::warn!(target: "power", "can't set the power profile: {e}");
            }
            done(result.is_ok());
        });
    }

    // Until the proxy is ready, or the call timeout passes.
    fn wait(&self, profile: &str, done: Done) {
        self.give_up_waiting();
        let weak = self.weak.clone();
        let timeout = Duration::from_millis(dbus::TIMEOUT_MS.unsigned_abs().into());
        self.wait_timeout.once(timeout, move || {
            if let Some((_, done)) = weak.upgrade().and_then(|d| d.waiting.take()) {
                done(false);
            }
        });
        self.waiting.replace(Some((profile.to_owned(), done)));
    }

    fn give_up_waiting(&self) {
        self.wait_timeout.stop();
        if let Some((_, done)) = self.waiting.take() {
            done(false);
        }
    }
}

impl Source for Daemons {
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
        Snapshot { stay_awake: self.inhibitor.wanted(), ..self.snapshot.borrow().clone() }
    }
}

impl Backend for Daemons {
    fn set_profile(&self, profile: &str, done: Done) {
        let connecting = self.following() && self.proxy.borrow().is_none();
        if connecting { self.wait(profile, done) } else { self.send(profile, done) }
    }

    fn stay_awake(&self, on: bool) {
        self.inhibitor.set(on);
        self.notifier.notify();
    }

    fn act(&self, action: Action) -> Outcome {
        Box::pin(logind::act(action))
    }
}
