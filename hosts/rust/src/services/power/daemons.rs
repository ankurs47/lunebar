// The D-Bus power backend: logind's name watched from the start, and while followed, a `Session`:
// logind's permissions asked once and a proxy for power-profiles-daemon on gio's cached
// properties. A profile set before the proxy is ready waits at the session's gate, up to the call
// timeout. Stopping drops the session, which ends what it was doing and fails what waited, and
// keeps the profile fields. Staying awake is the Wayland inhibitor's, followed or not.
use std::cell::RefCell;
use std::future::Future;
use std::rc::{Rc, Weak};

use gtk::gio;
use gtk::gio::prelude::*;
use gtk::glib::variant::ToVariant;

use super::StayAwake;
use super::{Action, Backend, Snapshot, logind, profiles};
use crate::platform::dbus::{self, Bus, NameWatch, Object, WatchedProxy};
use crate::platform::guard::Tasks;
use crate::services::core::source::{Notifier, ReadyGate, Source, Write};

const PROFILES: Object<'static> = Object {
    name: "org.freedesktop.UPower.PowerProfiles",
    path: "/org/freedesktop/UPower/PowerProfiles",
    iface: "org.freedesktop.UPower.PowerProfiles",
};

/// What exists only while followed.
struct Session {
    /// Open once the proxy is made.
    gate: ReadyGate,
    proxy: RefCell<Option<WatchedProxy>>,
    /// Asking logind, and making the proxy.
    tasks: Tasks,
}

impl Session {
    fn new() -> Self {
        Self {
            gate: ReadyGate::new(dbus::TIMEOUT, "power-profiles-daemon isn't available"),
            proxy: RefCell::default(),
            tasks: Tasks::default(),
        }
    }
}

pub struct Daemons {
    bus: Bus,
    watch: RefCell<Option<NameWatch>>,
    active: RefCell<Option<Session>>,
    snapshot: RefCell<Snapshot>,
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
            active: RefCell::default(),
            snapshot: RefCell::default(),
            inhibitor,
            notifier,
            weak: weak.clone(),
        });
        daemons.watch_logind();
        daemons
    }

    fn watch_logind(&self) {
        let weak = self.weak.clone();
        let watch = NameWatch::on_bus(&self.bus, dbus::logind::NAME, move |owner| {
            if let Some(d) = weak.upgrade() {
                d.snapshot.borrow_mut().logind = owner.is_some();
                d.notifier.notify();
            }
        });
        self.watch.replace(Some(watch));
    }

    fn following(&self) -> bool {
        self.active.borrow().is_some()
    }

    fn start(&self) {
        self.active.replace(Some(Session::new()));
        self.ask_logind();
        self.open_profiles();
    }

    fn stop(&self) {
        // Dropping the session ends its tasks and fails the requests waiting at its gate.
        self.active.take();
    }

    /// Runs `f` on the session, if followed.
    fn session<R>(&self, f: impl FnOnce(&Session) -> R) -> Option<R> {
        self.active.borrow().as_ref().map(f)
    }

    /// Runs the future `make` builds for as long as the session lasts.
    fn in_session<F: Future<Output = ()> + 'static>(
        &self,
        make: impl FnOnce(gio::Cancellable) -> F + 'static,
    ) {
        self.session(|s| s.tasks.spawn(make));
    }

    fn open_profiles(&self) {
        let (bus, weak) = (self.bus.clone(), self.weak.clone());
        self.in_session(|cancel| async move {
            let result = WatchedProxy::open(&bus, PROFILES, &cancel).await;
            let Some(d) = weak.upgrade() else { return };
            match result {
                Ok(proxy) => d.connected(proxy),
                Err(e) => {
                    log::warn!(target: "power", "can't reach power-profiles-daemon: {e}");
                    d.active
                        .borrow()
                        .iter()
                        .for_each(|s| s.gate.fail("power-profiles-daemon can't be reached"));
                }
            }
        });
    }

    fn ask_logind(&self) {
        let (weak, bus) = (self.weak.clone(), self.bus.clone());
        self.in_session(|_| async move {
            let can = logind::can(&bus).await;
            let Some(d) = weak.upgrade() else { return };
            d.snapshot.borrow_mut().can = can;
            d.notifier.notify();
        });
    }

    fn connected(&self, proxy: WatchedProxy) {
        let weak = self.weak.clone();
        let proxy = proxy.on_properties_changed(move || {
            if let Some(d) = weak.upgrade() {
                d.refresh();
            }
        });
        let active = self.active.borrow();
        let Some(session) = active.as_ref() else { return };
        session.proxy.replace(Some(proxy));
        drop(active);
        self.refresh();
        self.active.borrow().iter().for_each(|s| s.gate.open());
    }

    fn profiles_proxy(&self) -> Option<gio::DBusProxy> {
        self.session(|s| s.proxy.borrow().as_ref().map(|p| p.proxy().clone())).flatten()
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
    fn set_profile(&self, profile: &str) -> Write {
        let ready = self.active.borrow().as_ref().map(|s| s.gate.wait());
        let (weak, profile) = (self.weak.clone(), profile.to_variant());
        Box::pin(async move {
            ready.ok_or("power-profiles-daemon isn't followed")?.await?;
            let proxy = weak.upgrade().and_then(|d| d.profiles_proxy());
            let proxy = proxy.filter(|p| p.name_owner().is_some());
            let proxy = proxy.ok_or("power-profiles-daemon isn't running")?;
            dbus::set_property(&proxy, "ActiveProfile", profile)
                .await
                .map_err(|e| dbus::readable(&e))
        })
    }

    fn stay_awake(&self, on: bool) {
        self.inhibitor.set(on);
        self.notifier.notify();
    }

    fn act(&self, action: Action) -> Write {
        Box::pin({
            let bus = self.bus.clone();
            async move { logind::act(&bus, action).await }
        })
    }
}

#[cfg(test)]
mod tests {
    use std::cell::Cell;

    use futures_util::FutureExt;

    use super::super::fake::NoAwake;
    use crate::testing::{PrivateBus, connect, on_main_context, run_until};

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

    // `Daemons` on a private bus with no power-profiles-daemon; `None` where there's no dbus-daemon.
    fn daemons(bus: &Option<PrivateBus>) -> Option<Rc<Daemons>> {
        let Some(bus) = bus else {
            println!("skipped: no dbus-daemon");
            return None;
        };
        Some(Daemons::new(Bus::Given(connect(bus)), |_| Rc::new(NoAwake)))
    }

    #[test]
    fn a_profile_set_while_not_followed_is_refused() {
        on_main_context(|| {
            let bus = PrivateBus::start();
            let Some(daemons) = daemons(&bus) else { return };
            assert!(matches!(daemons.set_profile("balanced").now_or_never(), Some(Err(_))));
        });
    }

    #[test]
    fn stopping_fails_a_profile_waiting_for_the_daemon() {
        on_main_context(|| {
            let bus = PrivateBus::start();
            let Some(daemons) = daemons(&bus) else { return };
            daemons.follow(true);
            let waiting = daemons.set_profile("balanced");
            assert!(daemons.following());
            daemons.follow(false);
            assert!(matches!(waiting.now_or_never(), Some(Err(_))), "failed, not left waiting");
            assert!(!daemons.following(), "the session is gone");
        });
    }

    #[test]
    fn a_bus_that_cant_be_used_fails_later_profiles_at_once() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let connection = connect(&bus);
            connection.close_sync(gtk::gio::Cancellable::NONE).expect("a closed connection");
            let daemons = Daemons::new(Bus::Given(connection), |_| Rc::new(NoAwake));
            daemons.follow(true);
            let failed = || daemons.session(|s| s.gate.failure().is_some()).unwrap_or(false);
            assert!(run_until(failed), "the gate failed instead of waiting out its time");
            let late = daemons.set_profile("balanced").now_or_never();
            assert!(matches!(late, Some(Err(_))), "a later request fails at once");
        });
    }
}
