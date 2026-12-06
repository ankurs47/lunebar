// The UPower backend: while followed, a proxy for UPower itself (`OnBattery`, devices coming and
// going), one for its display device and one per device, all on gio's cached properties. Each
// change rebuilds the snapshot. When UPower goes the proxies' properties clear, so the display
// device is gone and the devices are dropped; when it comes back they're listed again. Stopping
// drops every proxy and keeps the snapshot. Replies for an older start are ignored.
use std::cell::{Cell, RefCell};
use std::collections::{BTreeMap, BTreeSet};
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::{Backend, Snapshot, convert};
use crate::dbus;

const NAME: &str = "org.freedesktop.UPower";
const PATH: &str = "/org/freedesktop/UPower";
const DISPLAY: &str = "/org/freedesktop/UPower/devices/DisplayDevice";
const DEVICE: &str = "org.freedesktop.UPower.Device";

pub struct UPower {
    generation: Cell<u64>,
    root: RefCell<Option<gio::DBusProxy>>,
    display: RefCell<Option<gio::DBusProxy>>,
    devices: RefCell<BTreeMap<String, gio::DBusProxy>>,
    /// Bumped when UPower's owner changes.
    owner_epoch: Cell<u64>,
    /// Devices UPower removed since they were last added.
    removed: RefCell<BTreeSet<String>>,
    snapshot: RefCell<Snapshot>,
    on_change: RefCell<Option<Rc<dyn Fn()>>>,
    weak: Weak<UPower>,
}

impl UPower {
    pub fn new() -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            generation: Cell::default(),
            root: RefCell::default(),
            display: RefCell::default(),
            devices: RefCell::default(),
            owner_epoch: Cell::default(),
            removed: RefCell::default(),
            snapshot: RefCell::default(),
            on_change: RefCell::default(),
            weak: weak.clone(),
        })
    }

    // Generations are odd while followed; a reply for another generation no longer counts.
    fn following(&self) -> bool {
        self.generation.get() % 2 == 1
    }

    fn start(&self) {
        let generation = self.generation.get() + 1;
        self.generation.set(generation);
        let weak = self.weak.clone();
        dbus::system_proxy(NAME, PATH, NAME, move |result| {
            let Some(u) = weak.upgrade().filter(|u| u.generation.get() == generation) else {
                return;
            };
            match result {
                Ok(proxy) => u.connected(proxy, generation),
                Err(e) => log::warn!(target: "battery", "can't reach the system bus: {e}"),
            }
        });
        self.add_device(DISPLAY.to_owned(), generation);
    }

    fn stop(&self) {
        self.generation.set(self.generation.get() + 1);
        self.root.replace(None);
        self.display.replace(None);
        self.devices.borrow_mut().clear();
        self.removed.borrow_mut().clear();
    }

    // This start's UPower, if it's still the current one: a proxy GLib still holds after `stop()`
    // (a call in flight) may signal late.
    fn current(weak: &Weak<Self>, generation: u64) -> Option<Rc<Self>> {
        weak.upgrade().filter(|u| u.generation.get() == generation)
    }

    fn connected(&self, proxy: gio::DBusProxy, generation: u64) {
        let weak = self.weak.clone();
        dbus::on_properties_changed(&proxy, move || {
            if let Some(u) = Self::current(&weak, generation) {
                u.refresh();
            }
        });
        let weak = self.weak.clone();
        dbus::on_owner_changed(&proxy, move |owned| {
            if let Some(u) = Self::current(&weak, generation) {
                u.owner_changed(owned, generation);
            }
        });
        let weak = self.weak.clone();
        dbus::on_signal(&proxy, move |signal, parameters| {
            if let Some(u) = Self::current(&weak, generation) {
                u.signal(signal, parameters, generation);
            }
        });
        let owned = proxy.name_owner().is_some();
        self.root.replace(Some(proxy));
        self.owner_changed(owned, generation);
    }

    // Each owner lists its own devices: proxies asked for under an earlier one are dropped.
    fn owner_changed(&self, owned: bool, generation: u64) {
        self.owner_epoch.set(self.owner_epoch.get() + 1);
        self.removed.borrow_mut().clear();
        if owned {
            self.enumerate(generation);
        } else {
            self.devices.borrow_mut().clear();
            self.refresh();
        }
    }

    fn signal(&self, signal: &str, parameters: &glib::Variant, generation: u64) {
        let Some((path,)) = parameters.get::<(glib::variant::ObjectPath,)>() else { return };
        let path = path.as_str().to_owned();
        match signal {
            "DeviceAdded" => self.add_device(path, generation),
            "DeviceRemoved" => {
                self.devices.borrow_mut().remove(&path);
                self.removed.borrow_mut().insert(path);
                self.refresh();
            }
            _ => {}
        }
    }

    fn enumerate(&self, generation: u64) {
        let Some(root) = self.root.borrow().clone() else { return };
        let epoch = self.owner_epoch.get();
        let weak = self.weak.clone();
        root.call(
            "EnumerateDevices",
            None,
            gio::DBusCallFlags::NONE,
            dbus::TIMEOUT_MS,
            gio::Cancellable::NONE,
            move |result| {
                // An earlier owner's list doesn't count once another owner has listed its own.
                let Some(u) = Self::current(&weak, generation) else { return };
                if u.owner_epoch.get() != epoch {
                    return;
                }
                let paths = result.ok().and_then(|v| v.get::<(Vec<glib::variant::ObjectPath>,)>());
                match paths {
                    Some((paths,)) => paths
                        .into_iter()
                        .for_each(|p| u.add_device(p.as_str().to_owned(), generation)),
                    None => log::warn!(target: "battery", "UPower didn't list its devices"),
                }
            },
        );
    }

    // A proxy for the device at `path`; the display device's is kept apart from the list, and
    // follows UPower's owner itself. A listed device removed, or whose owner went, while its proxy
    // was being made is left out.
    fn add_device(&self, path: String, generation: u64) {
        self.removed.borrow_mut().remove(&path);
        let epoch = self.owner_epoch.get();
        let weak = self.weak.clone();
        dbus::system_proxy(NAME, &path.clone(), DEVICE, move |result| {
            let Some(u) = Self::current(&weak, generation) else { return };
            let Ok(proxy) = result else { return };
            let weak = u.weak.clone();
            dbus::on_properties_changed(&proxy, move || {
                if let Some(u) = Self::current(&weak, generation) {
                    u.refresh();
                }
            });
            if path == DISPLAY {
                u.display.replace(Some(proxy));
            } else if epoch == u.owner_epoch.get() && !u.removed.borrow().contains(&path) {
                u.devices.borrow_mut().insert(path, proxy);
            }
            u.refresh();
        });
    }

    // Stopped, the snapshot stays as it was.
    fn refresh(&self) {
        if !self.following() {
            return;
        }
        let snapshot = Snapshot {
            on_battery: self
                .root
                .borrow()
                .as_ref()
                .and_then(|r| dbus::property(r, "OnBattery"))
                .unwrap_or(false),
            display: self.display.borrow().as_ref().and_then(|p| device_of(DISPLAY, p)),
            devices: self.devices.borrow().iter().filter_map(|(id, p)| device_of(id, p)).collect(),
        };
        // Published values are compared NaN-aware there, so an unchanged snapshot sends nothing.
        self.snapshot.replace(snapshot);
        let on_change = self.on_change.borrow().clone();
        if let Some(f) = on_change {
            f();
        }
    }
}

fn device_of(id: &str, proxy: &gio::DBusProxy) -> Option<super::Device> {
    convert::device(id, |name| proxy.cached_property(name))
}

impl Backend for UPower {
    fn listen(&self, on_change: Rc<dyn Fn()>) {
        *self.on_change.borrow_mut() = Some(on_change);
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
