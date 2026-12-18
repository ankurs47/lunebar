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

use super::StayAwake;
use super::{Action, Backend, Outcome, Snapshot, logind, profiles};
use crate::dbus::{self, Bus, NameWatch, Object, WatchedProxy};
use crate::guard::Timer;
use crate::source::{Notifier, Source};

const PROFILES: Object<'static> = Object {
    name: "org.freedesktop.UPower.PowerProfiles",
    path: "/org/freedesktop/UPower/PowerProfiles",
    iface: "org.freedesktop.UPower.PowerProfiles",
};

type Done = Box<dyn FnOnce(bool)>;

pub struct Daemons {
    bus: Bus,
    watch: RefCell<Option<NameWatch>>,
    generation: Cell<u64>,
    proxy: RefCell<Option<WatchedProxy>>,
    /// Making the proxy, until `connected`.
    opening: RefCell<Option<glib::JoinHandle<()>>>,
    snapshot: RefCell<Snapshot>,
    /// The profile asked for while connecting, until `wait_timeout`.
    waiting: RefCell<Option<(String, Done)>>,
    wait_timeout: Timer,
    inhibitor: Rc<dyn StayAwake>,
    notifier: Rc<Notifier>,
    weak: Weak<Daemons>,
}

impl Daemons {
    /// `awake` makes what holds the session awake, given what to call when it changes by itself.
    pub fn new(bus: Bus, awake: impl FnOnce(Box<dyn Fn()>) -> Rc<dyn StayAwake>) -> Rc<Self> {
        let notifier = Rc::new(Notifier::default());
        let inhibitor = awake(Box::new({
            let notifier = Rc::downgrade(&notifier);
            move || notifier.upgrade().iter().for_each(|n| n.notify())
        }));
        let daemons = Rc::new_cyclic(|weak| Self {
            bus,
            watch: RefCell::default(),
            generation: Cell::default(),
            proxy: RefCell::default(),
            opening: RefCell::default(),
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
        let watch = NameWatch::on_bus(&self.bus, logind::NAME, move |owner| {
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
        self.open_profiles();
    }

    fn open_profiles(&self) {
        let opening = WatchedProxy::open(&self.bus, PROFILES, &gio::Cancellable::new());
        let weak = self.weak.clone();
        let task = glib::spawn_future_local(async move {
            let result = opening.await;
            let Some(d) = weak.upgrade() else { return };
            d.opening.take();
            match result {
                Ok(proxy) => d.connected(proxy),
                Err(e) => {
                    log::warn!(target: "power", "can't reach power-profiles-daemon: {e}");
                    d.give_up_waiting();
                }
            }
        });
        self.opening.replace(Some(task));
    }

    fn ask_logind(&self, generation: u64) {
        let (weak, bus) = (self.weak.clone(), self.bus.clone());
        glib::spawn_future_local(async move {
            let can = logind::can(&bus).await;
            let Some(d) = weak.upgrade().filter(|d| d.generation.get() == generation) else {
                return;
            };
            d.snapshot.borrow_mut().can = can;
            d.notifier.notify();
        });
    }

    fn stop(&self) {
        self.generation.set(self.generation.get() + 1);
        self.opening.take().iter().for_each(|task| task.abort());
        self.proxy.replace(None);
        self.give_up_waiting();
    }

    fn connected(&self, proxy: WatchedProxy) {
        let weak = self.weak.clone();
        let proxy = proxy.on_properties_changed(move || {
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

    fn profiles_proxy(&self) -> Option<gio::DBusProxy> {
        self.proxy.borrow().as_ref().map(|p| p.proxy().clone())
    }

    fn refresh(&self) {
        let Some(proxy) = self.profiles_proxy() else { return };
        let (profile, profiles, degraded) = profiles::read(|name: &str| dbus::cached(&proxy, name));
        {
            let mut s = self.snapshot.borrow_mut();
            (s.profile, s.profiles, s.degraded) = (profile, profiles, degraded);
        }
        self.notifier.notify();
    }

    fn send(&self, profile: &str, done: Done) {
        let Some(proxy) = self.profiles_proxy().filter(|p| p.name_owner().is_some()) else {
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
        Box::pin({
            let bus = self.bus.clone();
            async move { logind::act(&bus, action).await }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[derive(Default)]
    struct FakeAwake {
        on: Cell<bool>,
        changed: RefCell<Option<Box<dyn Fn()>>>,
    }

    impl StayAwake for FakeAwake {
        fn wanted(&self) -> bool {
            self.on.get()
        }

        fn set(&self, on: bool) {
            self.on.set(on);
        }
    }

    // `Daemons` over a fake that keeps the callback it was given.
    fn with_fake() -> (Rc<Daemons>, Rc<FakeAwake>) {
        let fake = Rc::new(FakeAwake::default());
        let given = fake.clone();
        let daemons = Daemons::new(Bus::System, move |changed| {
            *given.changed.borrow_mut() = Some(changed);
            given
        });
        (daemons, fake)
    }

    #[test]
    fn staying_awake_is_held_by_what_was_injected() {
        crate::testing::on_main_context(|| {
            let (daemons, fake) = with_fake();
            assert!(!daemons.snapshot().stay_awake);
            daemons.stay_awake(true);
            assert!(fake.on.get());
            assert!(daemons.snapshot().stay_awake);
            fake.set(false);
            assert!(!daemons.snapshot().stay_awake, "the snapshot reads the holder");
        });
    }

    #[test]
    fn the_holder_can_tell_the_backend_it_changed() {
        crate::testing::on_main_context(|| {
            let (daemons, fake) = with_fake();
            let notified = Rc::new(Cell::new(0));
            let counted = notified.clone();
            daemons.listen(Rc::new(move || counted.set(counted.get() + 1)));
            let before = notified.get();
            fake.changed.borrow().as_ref().expect("given a callback")();
            assert_eq!(notified.get(), before + 1);
        });
    }
}
