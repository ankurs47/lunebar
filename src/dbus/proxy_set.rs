// One kind of object a daemon has many of (NetworkManager's devices, UPower's batteries, ...): a
// proxy per path, for one interface. `sync` makes the proxies a wanted set lacks and drops the
// rest; each new proxy, each one that couldn't be made and each change to one, calls the owner
// back. A proxy still being made when its path stops being wanted, or the set is cleared or
// dropped, is abandoned with its task.
use std::cell::RefCell;
use std::collections::{BTreeMap, BTreeSet};
use std::rc::{Rc, Weak};

use gtk::{gio, glib};

use super::{Bus, Object, Props, WatchedProxy};

/// Called once for each proxy made, with its path and the proxy it is to follow; it gives the proxy
/// back, with whatever handlers it adds (they go when the proxy does).
pub type Hook = Rc<dyn Fn(&str, WatchedProxy) -> WatchedProxy>;

pub struct ProxySet {
    bus: Bus,
    name: &'static str,
    iface: &'static str,
    proxies: RefCell<BTreeMap<String, WatchedProxy>>,
    making: RefCell<BTreeMap<String, glib::JoinHandle<()>>>,
    on_change: Rc<dyn Fn()>,
    on_new: Option<Hook>,
    weak: Weak<ProxySet>,
}

impl ProxySet {
    /// Proxies for `iface` of `name`'s objects on `bus`; `on_change()` after each new proxy, each
    /// that couldn't be made, and each change to one.
    pub fn new(
        bus: Bus,
        name: &'static str,
        iface: &'static str,
        on_change: Rc<dyn Fn()>,
    ) -> Rc<Self> {
        Self::with_hook(bus, name, iface, on_change, None)
    }

    /// As `new`, and `on_new(path, proxy)` once for each proxy made, before `on_change`.
    pub fn with_hook(
        bus: Bus,
        name: &'static str,
        iface: &'static str,
        on_change: Rc<dyn Fn()>,
        on_new: Option<Hook>,
    ) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            bus,
            name,
            iface,
            proxies: RefCell::default(),
            making: RefCell::default(),
            on_change,
            on_new,
            weak: weak.clone(),
        })
    }

    /// Follows the objects in `wanted`, and only those.
    pub fn sync(&self, wanted: &BTreeSet<String>) {
        self.proxies.borrow_mut().retain(|path, _| wanted.contains(path));
        self.making.borrow_mut().retain(|path, task| keep_or_abort(wanted.contains(path), task));
        for path in self.missing(wanted) {
            self.make(path);
        }
    }

    fn missing(&self, wanted: &BTreeSet<String>) -> Vec<String> {
        let (proxies, making) = (self.proxies.borrow(), self.making.borrow());
        let missing =
            wanted.iter().filter(|p| !proxies.contains_key(*p) && !making.contains_key(*p));
        missing.cloned().collect()
    }

    fn make(&self, path: String) {
        let at = Object { name: self.name, path: &path, iface: self.iface };
        let making = super::proxy(&self.bus, at, &gio::Cancellable::new());
        let (weak, made_path) = (self.weak.clone(), path.clone());
        let task = glib::spawn_future_local(async move {
            let made = making.await;
            let Some(set) = weak.upgrade() else { return };
            if set.making.borrow_mut().remove(&made_path).is_none() {
                return;
            }
            match made {
                Ok(proxy) => set.adopt(made_path, proxy),
                // Still a change: whoever waits for the set to settle hears that it has.
                Err(e) => {
                    log::debug!(target: "dbus", "no proxy for {made_path}: {e}");
                    (set.on_change)();
                }
            }
        });
        self.making.borrow_mut().insert(path, task);
    }

    fn adopt(&self, path: String, proxy: gio::DBusProxy) {
        let on_change = self.on_change.clone();
        let watched = WatchedProxy::new(proxy).on_properties_changed(move || on_change());
        let watched = match &self.on_new {
            Some(on_new) => on_new(&path, watched),
            None => watched,
        };
        self.proxies.borrow_mut().insert(path, watched);
        (self.on_change)();
    }

    /// Drops every proxy, and those still being made.
    pub fn clear(&self) {
        self.proxies.borrow_mut().clear();
        self.making.take().into_values().for_each(|task| task.abort());
    }

    /// No proxy is still being made.
    pub fn settled(&self) -> bool {
        self.making.borrow().is_empty()
    }

    pub fn get(&self, path: &str) -> Option<gio::DBusProxy> {
        self.proxies.borrow().get(path).map(|p| p.proxy().clone())
    }

    pub fn paths(&self) -> BTreeSet<String> {
        self.proxies.borrow().keys().cloned().collect()
    }

    /// Each object's cached properties, by path.
    pub fn props(&self) -> BTreeMap<String, Props> {
        let proxies = self.proxies.borrow();
        proxies.iter().map(|(path, p)| (path.clone(), super::cached_all(p.proxy()))).collect()
    }
}

fn keep_or_abort(keep: bool, task: &glib::JoinHandle<()>) -> bool {
    if !keep {
        task.abort();
    }
    keep
}

impl Drop for ProxySet {
    fn drop(&mut self) {
        self.clear();
    }
}

#[cfg(test)]
#[path = "proxy_set_tests.rs"]
mod tests;
