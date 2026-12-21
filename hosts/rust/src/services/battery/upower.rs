// The UPower backend: while followed, a proxy for UPower itself (`OnBattery`, devices coming and
// going) and a `ProxySet` of its devices, the display device among them, all on gio's cached
// properties. Each change rebuilds the snapshot. When UPower goes the proxies' properties clear,
// so the display device is gone and the other devices are dropped; when it comes back they're
// listed again. Stopping drops every proxy and keeps the snapshot.
use std::cell::RefCell;
use std::collections::BTreeSet;
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::glib;

use super::{Device, Snapshot, convert};
use crate::platform::dbus::{self, Bus, Object, ProxySet, WatchedProxy};
use crate::platform::guard::{Task, Tasks};
use crate::services::core::source::{Notifier, Source};

const NAME: &str = "org.freedesktop.UPower";
const DISPLAY: &str = "/org/freedesktop/UPower/devices/DisplayDevice";
const DEVICE: &str = "org.freedesktop.UPower.Device";
const ROOT: Object<'static> = Object { name: NAME, path: "/org/freedesktop/UPower", iface: NAME };

/// What exists only while followed.
#[derive(Default)]
struct Session {
    root: RefCell<Option<WatchedProxy>>,
    /// The paths UPower listed or announced, besides the display device.
    listed: RefCell<BTreeSet<String>>,
    /// Devices UPower removed since they were last added.
    removed: RefCell<BTreeSet<String>>,
    /// Making the root proxy.
    opening: Tasks,
    /// Asking for the device list; another owner abandons it.
    listing: RefCell<Option<Task>>,
}

pub struct UPower {
    bus: Bus,
    active: RefCell<Option<Session>>,
    devices: Rc<ProxySet>,
    snapshot: RefCell<Snapshot>,
    notifier: Notifier,
    weak: Weak<UPower>,
}

impl UPower {
    pub fn new(bus: Bus) -> Rc<Self> {
        Rc::new_cyclic(|weak: &Weak<UPower>| {
            let refresh = weak.clone();
            let on_change = Rc::new(move || refresh.upgrade().iter().for_each(|u| u.refresh()));
            Self {
                devices: ProxySet::new(bus.clone(), NAME, DEVICE, on_change),
                bus,
                active: RefCell::default(),
                snapshot: RefCell::default(),
                notifier: Notifier::default(),
                weak: weak.clone(),
            }
        })
    }

    fn following(&self) -> bool {
        self.active.borrow().is_some()
    }

    /// Runs `f` on the session, if followed.
    fn session<R>(&self, f: impl FnOnce(&Session) -> R) -> Option<R> {
        self.active.borrow().as_ref().map(f)
    }

    fn start(&self) {
        self.active.replace(Some(Session::default()));
        self.follow_devices();
        let (bus, weak) = (self.bus.clone(), self.weak.clone());
        self.session(|s| {
            s.opening.spawn(|cancel| async move {
                let result = WatchedProxy::open(&bus, ROOT, &cancel).await;
                let Some(u) = weak.upgrade() else { return };
                match result {
                    Ok(proxy) => u.connected(proxy),
                    Err(e) => log::warn!(target: "battery", "can't reach UPower: {e}"),
                }
            })
        });
    }

    fn stop(&self) {
        // Dropping the session frees the root proxy and abandons what is being made or listed.
        self.active.take();
        self.devices.clear();
    }

    fn connected(&self, proxy: WatchedProxy) {
        let (changed, owner, signals) = (self.weak.clone(), self.weak.clone(), self.weak.clone());
        let proxy = proxy
            .on_properties_changed(move || changed.upgrade().iter().for_each(|u| u.refresh()))
            .on_owner_changed(move |owned| {
                owner.upgrade().iter().for_each(|u| u.owner_changed(owned));
            })
            .on_signal(move |signal, parameters| {
                signals.upgrade().iter().for_each(|u| u.signal(signal, parameters));
            });
        let owned = proxy.proxy().name_owner().is_some();
        self.session(|s| s.root.replace(Some(proxy)));
        self.owner_changed(owned);
    }

    // Each owner lists its own devices: the list asked of an earlier one is abandoned.
    fn owner_changed(&self, owned: bool) {
        self.session(|s| {
            s.listing.take();
            s.listed.borrow_mut().clear();
            s.removed.borrow_mut().clear();
        });
        self.follow_devices();
        if owned {
            self.list_devices();
        } else {
            self.refresh();
        }
    }

    fn signal(&self, signal: &str, parameters: &glib::Variant) {
        let Some((path,)) = parameters.get::<(glib::variant::ObjectPath,)>() else { return };
        let path = path.as_str().to_owned();
        match signal {
            "DeviceAdded" => {
                self.session(|s| {
                    s.removed.borrow_mut().remove(&path);
                    s.listed.borrow_mut().insert(path);
                });
                self.follow_devices();
            }
            "DeviceRemoved" => {
                self.session(|s| {
                    s.listed.borrow_mut().remove(&path);
                    s.removed.borrow_mut().insert(path);
                });
                self.follow_devices();
                self.refresh();
            }
            _ => {}
        }
    }

    fn list_devices(&self) {
        let connection = self.session(|s| s.root.borrow().as_ref().map(|r| r.proxy().connection()));
        let Some(connection) = connection.flatten() else { return };
        let weak = self.weak.clone();
        let task = Task::spawn(|_| async move {
            let reply = dbus::call(&connection, ROOT, "EnumerateDevices", None).await;
            let Some(u) = weak.upgrade() else { return };
            // Done: let go of the task, which is this one.
            let this = u.session(|s| s.listing.take()).flatten();
            this.into_iter().for_each(Task::detach);
            let paths = reply.ok().and_then(|v| v.get::<(Vec<glib::variant::ObjectPath>,)>());
            match paths {
                Some((paths,)) => u.add_listed(paths.iter().map(|p| p.as_str().to_owned())),
                None => log::warn!(target: "battery", "UPower didn't list its devices"),
            }
        });
        self.session(|s| s.listing.replace(Some(task)));
    }

    // A device removed while the list was on its way is left out.
    fn add_listed(&self, paths: impl IntoIterator<Item = String>) {
        self.session(|s| {
            let removed = s.removed.borrow();
            s.listed.borrow_mut().extend(paths.into_iter().filter(|p| !removed.contains(p)));
        });
        self.follow_devices();
    }

    // The display device is always followed; it has no properties while UPower has no owner.
    fn follow_devices(&self) {
        let mut wanted = self.session(|s| s.listed.borrow().clone()).unwrap_or_default();
        wanted.insert(DISPLAY.to_owned());
        self.devices.sync(&wanted);
    }

    // Stopped, the snapshot stays as it was.
    fn refresh(&self) {
        let Some(on_battery) = self.session(|s| {
            s.root.borrow().as_ref().and_then(|r| dbus::property(r.proxy(), "OnBattery"))
        }) else {
            return;
        };
        let others = self.devices.paths().into_iter().filter(|id| id != DISPLAY);
        let snapshot = Snapshot {
            on_battery: on_battery.unwrap_or(false),
            display: self.device(DISPLAY),
            devices: others.filter_map(|id| self.device(&id)).collect(),
        };
        // Published values are compared there, so an unchanged snapshot sends nothing.
        self.snapshot.replace(snapshot);
        self.notifier.notify();
    }

    fn device(&self, id: &str) -> Option<Device> {
        let proxy = self.devices.get(id)?;
        convert::device(id, |name: &str| dbus::cached(&proxy, name))
    }
}

impl Source for UPower {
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
mod tests {
    use super::*;
    use crate::fakes::bus::PrivateBus;
    use crate::testing::{connect, on_main_context, run_until};

    #[test]
    fn stopping_frees_the_proxies_and_keeps_the_snapshot() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let upower = UPower::new(Bus::Given(connect(&bus)));
            upower.follow(true);
            let ready = || {
                upower.session(|s| s.root.borrow().is_some()) == Some(true)
                    && upower.devices.settled()
            };
            assert!(run_until(ready), "proxies for a UPower that isn't running");
            assert_eq!(upower.snapshot(), Snapshot::default());
            let root = upower
                .session(|s| s.root.borrow().as_ref().map(|r| r.proxy().downgrade()))
                .flatten();
            let display = upower.devices.get(DISPLAY).map(|p| p.downgrade());

            upower.follow(false);
            assert!(root.is_some_and(|p| p.upgrade().is_none()), "the root proxy is freed");
            assert!(display.is_some_and(|p| p.upgrade().is_none()), "the display proxy is freed");
            assert!(upower.devices.paths().is_empty());
        });
    }
}
