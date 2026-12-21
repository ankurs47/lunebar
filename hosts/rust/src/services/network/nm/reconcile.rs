// On every change: the model the cached properties make, the objects it names followed, and the
// snapshot it makes published.
use std::collections::BTreeSet;

use gtk::gio::prelude::*;
use gtk::glib;

use super::super::convert::{self, Model};
use super::NetworkManager;
use crate::platform::dbus;

impl NetworkManager {
    /// Whether the first round has loaded: both roots, every object asked for, and every
    /// profile's settings, so a request sees the devices and profiles there are.
    pub(super) fn loaded(&self) -> bool {
        let roots = self
            .session(|s| s.root.borrow().is_some() && s.settings_root.borrow().is_some())
            == Some(true);
        let profiles = self.kinds.profiles.paths();
        let settings = self.settings.borrow();
        roots
            && self.kinds.all().iter().all(|k| k.settled())
            && profiles.iter().all(|p| settings.contains_key(p))
    }

    /// The model the cached properties make.
    pub(super) fn model(&self) -> Model {
        let root_proxy = self.root_proxy();
        let root = root_proxy.as_ref().map(dbus::cached_all).unwrap_or_default();
        let profiles = self.kinds.profiles.paths();
        let settings = self.settings.borrow();
        Model {
            available: root_proxy.is_some_and(|r| r.name_owner().is_some()),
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

    /// Queues one `reconcile` on an idle. A burst of changes (every property of every object
    /// followed, on connect) builds the model once, not once per change. From idle also because
    /// `follow` runs inside a reader's lease, and a snapshot published there would land in the
    /// middle of that reader's computation.
    pub(super) fn refresh(&self) {
        if self.refresh_queued.replace(true) {
            return;
        }
        let weak = self.weak.clone();
        glib::idle_add_local_once(move || {
            if let Some(nm) = weak.upgrade() {
                nm.refresh_queued.set(false);
                nm.reconcile();
            }
        });
    }

    // Follows what the model names, then publishes what it makes. New proxies call back here.
    fn reconcile(&self) {
        if self.root_proxy().is_none() {
            return;
        }
        let model = self.model();
        self.sync(&model);
        self.scan_if_due();
        self.publish(&model);
        if self.loaded() {
            self.session(|s| s.ready.open());
        }
        self.session(|s| s.waits.check(&model));
        self.notifier.notify();
    }

    // The model's snapshot, keeping the rates and, while the networks feed is stopped (which
    // follows only the active network), the networks.
    fn publish(&self, model: &Model) {
        let mut next = convert::snapshot(model);
        if model.available {
            let last = self.snapshot.borrow();
            (next.rx_rate, next.tx_rate) = (last.rx_rate, last.tx_rate);
            if !self.follow.get().networks {
                next.networks = last.networks.clone();
            }
        }
        self.snapshot.replace(next);
    }

    fn sync(&self, model: &Model) {
        let wanted = convert::wanted(model, self.follow.get().networks);
        let k = &self.kinds;
        k.devices.sync(&wanted.devices);
        k.wireless.sync(&wanted.wireless);
        k.active.sync(&wanted.active);
        k.ip4.sync(&wanted.ip4);
        k.access_points.sync(&wanted.access_points);
        let profiles = self.profile_paths();
        k.profiles.sync(&profiles);
        self.settings.borrow_mut().retain(|path, _| profiles.contains(path));
    }

    /// The profiles NetworkManager's settings list.
    fn profile_paths(&self) -> BTreeSet<String> {
        let paths = self.session(|s| {
            let root = s.settings_root.borrow();
            root.as_ref().and_then(|r| {
                dbus::property::<Vec<glib::variant::ObjectPath>>(r.proxy(), "Connections")
            })
        });
        paths.flatten().unwrap_or_default().into_iter().map(|p| p.as_str().to_owned()).collect()
    }
}
