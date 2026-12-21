// logind D-Bus descriptors and suspend/resume notifications (org.freedesktop.login1): shared by
// the power service, brightness backlight writes and timer catch-up after suspend.
use std::cell::RefCell;
use std::fmt::Display;
use std::rc::Rc;

use gtk::{gio, glib};

use super::Object;

pub const NAME: &str = "org.freedesktop.login1";
pub const MANAGER_PATH: &str = "/org/freedesktop/login1";
pub const MANAGER: &str = "org.freedesktop.login1.Manager";
pub const MANAGER_OBJECT: Object<'static> =
    Object { name: NAME, path: MANAGER_PATH, iface: MANAGER };
pub const SESSION: Object<'static> = Object {
    name: NAME,
    path: "/org/freedesktop/login1/session/auto",
    iface: "org.freedesktop.login1.Session",
};

/// Calls its function on each resume, until dropped.
pub struct Resumes {
    subscription: Rc<RefCell<Option<gio::SignalSubscription>>>,
    connecting: Option<glib::JoinHandle<()>>,
}

impl Resumes {
    #[cfg(test)]
    pub fn new(connection: &gio::DBusConnection, f: impl Fn() + 'static) -> Self {
        let subscription = Rc::new(RefCell::new(Some(follow(connection, f))));
        Self { subscription, connecting: None }
    }

    /// As `new`, on the bus `connecting` gives; without one there are none.
    pub fn on<E: Display>(
        connecting: impl Future<Output = Result<gio::DBusConnection, E>> + 'static,
        f: impl Fn() + 'static,
    ) -> Self {
        let subscription = Rc::new(RefCell::new(None));
        let weak = Rc::downgrade(&subscription);
        let connecting = glib::spawn_future_local(async move {
            let connected = connecting.await;
            let Some(subscription) = weak.upgrade() else { return };
            match connected {
                Ok(connection) => _ = subscription.replace(Some(follow(&connection, f))),
                Err(e) => log::debug!(target: "power", "no system bus to hear resumes on: {e}"),
            }
        });
        Self { subscription, connecting: Some(connecting) }
    }
}

fn follow(connection: &gio::DBusConnection, f: impl Fn() + 'static) -> gio::SignalSubscription {
    connection.subscribe_to_signal(
        Some(NAME),
        Some(MANAGER),
        Some("PrepareForSleep"),
        Some(MANAGER_PATH),
        None,
        gio::DBusSignalFlags::NONE,
        move |signal| {
            if signal.parameters.get::<(bool,)>() == Some((false,)) {
                f();
            }
        },
    )
}

impl Drop for Resumes {
    fn drop(&mut self) {
        if let Some(connecting) = self.connecting.take() {
            connecting.abort();
        }
        self.subscription.take();
    }
}

#[cfg(test)]
mod tests {
    use std::cell::Cell;

    use gtk::glib::variant::ToVariant;

    use super::*;
    use crate::platform::dbus::NameOwner;
    use crate::testing::{PrivateBus, connect, on_main_context, round_trip, run_until, spin};

    #[test]
    fn calls_on_each_resume_and_not_before_sleep_nor_once_dropped() {
        on_main_context(|| {
            let context = glib::MainContext::default();
            let _owned = context.acquire().expect("the main context");
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let logind = connect(&bus);
            let owned = Rc::new(Cell::new(false));
            let _name = NameOwner::new(&logind, NAME, {
                let owned = owned.clone();
                move |held| owned.set(held)
            });
            assert!(run_until(|| owned.get()), "the fake logind owns its name");
            let resumed = Rc::new(Cell::new(0));
            let count = resumed.clone();
            let listening = connect(&bus);
            let resumes = Resumes::new(&listening, move || count.set(count.get() + 1));
            // The match rule goes out on `listening`, the signals on `logind`: without this, the
            // bus could route them before it has the rule, and drop them.
            round_trip(&listening);
            let sleep = |going: bool| {
                let args = (going,).to_variant();
                logind.emit_signal(None, MANAGER_PATH, MANAGER, "PrepareForSleep", Some(&args))
            };
            sleep(true).expect("sent");
            sleep(false).expect("sent");
            assert!(run_until(|| resumed.get() == 1), "the resume");
            spin(20);
            assert_eq!(resumed.get(), 1, "going to sleep is not a resume");
            drop(resumes);
            sleep(false).expect("sent");
            spin(50);
            assert_eq!(resumed.get(), 1, "nothing after the drop");
        });
    }
}
