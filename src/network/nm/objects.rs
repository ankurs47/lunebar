// One kind of NetworkManager object (devices, active connections, access points, ...): a proxy per
// path, for one interface. `sync` makes the proxies a wanted set lacks and drops the rest; each new
// proxy, and each change to one, calls the owner back. Proxies asked for before a `clear` are
// dropped when they arrive.
use std::cell::{Cell, RefCell};
use std::collections::{BTreeMap, BTreeSet};
use std::rc::{Rc, Weak};

use gtk::gio;

use super::super::convert::Props;
use crate::dbus;

const NAME: &str = "org.freedesktop.NetworkManager";

/// Called once for each proxy made: its path and the proxy.
pub type Hook = Rc<dyn Fn(&str, &gio::DBusProxy)>;

pub struct Objects {
    iface: &'static str,
    proxies: RefCell<BTreeMap<String, gio::DBusProxy>>,
    asked: RefCell<BTreeSet<String>>,
    generation: Cell<u64>,
    on_change: Rc<dyn Fn()>,
    on_new: Option<Hook>,
    weak: Weak<Objects>,
}

impl Objects {
    /// `on_change()` after each new proxy and each change to one.
    pub fn new(iface: &'static str, on_change: Rc<dyn Fn()>) -> Rc<Self> {
        Self::with_hook(iface, on_change, None)
    }

    /// As `new`, and `on_new(path, proxy)` once for each proxy made, before `on_change`.
    pub fn with_hook(
        iface: &'static str,
        on_change: Rc<dyn Fn()>,
        on_new: Option<Hook>,
    ) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            iface,
            proxies: RefCell::default(),
            asked: RefCell::default(),
            generation: Cell::default(),
            on_change,
            on_new,
            weak: weak.clone(),
        })
    }

    /// Follows the objects in `wanted`, and only those.
    pub fn sync(&self, wanted: &BTreeSet<String>) {
        self.proxies.borrow_mut().retain(|path, _| wanted.contains(path));
        self.asked.borrow_mut().retain(|path| wanted.contains(path));
        let missing: Vec<String> = wanted
            .iter()
            .filter(|p| {
                !self.proxies.borrow().contains_key(*p) && !self.asked.borrow().contains(*p)
            })
            .cloned()
            .collect();
        for path in missing {
            self.ask(path);
        }
    }

    fn ask(&self, path: String) {
        self.asked.borrow_mut().insert(path.clone());
        let (weak, generation) = (self.weak.clone(), self.generation.get());
        dbus::system_proxy(NAME, &path.clone(), self.iface, move |result| {
            let Some(objects) = weak.upgrade().filter(|o| o.generation.get() == generation) else {
                return;
            };
            // No longer wanted while it was being made.
            if !objects.asked.borrow_mut().remove(&path) {
                return;
            }
            if let Ok(proxy) = result {
                objects.adopt(path, proxy);
            }
        });
    }

    fn adopt(&self, path: String, proxy: gio::DBusProxy) {
        let on_change = self.on_change.clone();
        dbus::on_properties_changed(&proxy, move || on_change());
        if let Some(on_new) = &self.on_new {
            on_new(&path, &proxy);
        }
        self.proxies.borrow_mut().insert(path, proxy);
        (self.on_change)();
    }

    /// Drops every proxy, and those still being made.
    pub fn clear(&self) {
        self.generation.set(self.generation.get() + 1);
        self.proxies.borrow_mut().clear();
        self.asked.borrow_mut().clear();
    }

    /// No proxy is still being made.
    pub fn settled(&self) -> bool {
        self.asked.borrow().is_empty()
    }

    pub fn get(&self, path: &str) -> Option<gio::DBusProxy> {
        self.proxies.borrow().get(path).cloned()
    }

    pub fn paths(&self) -> BTreeSet<String> {
        self.proxies.borrow().keys().cloned().collect()
    }

    /// Each object's cached properties, by path.
    pub fn props(&self) -> BTreeMap<String, Props> {
        self.proxies.borrow().iter().map(|(path, p)| (path.clone(), props(p))).collect()
    }
}

/// A proxy's cached properties, unboxed.
pub fn props(proxy: &gio::DBusProxy) -> Props {
    use gtk::gio::prelude::*;
    proxy
        .cached_property_names()
        .iter()
        .filter_map(|name| Some((name.to_string(), dbus::cached(proxy, name)?)))
        .collect()
}
