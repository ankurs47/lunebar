// The NetworkManager objects the backend follows, one `ProxySet` per interface.
use std::rc::Rc;

use super::NAME;
use crate::platform::dbus::{Bus, Hook, ProxySet};

/// One kind of object per interface.
pub(super) struct Kinds {
    pub(super) devices: Rc<ProxySet>,
    pub(super) wireless: Rc<ProxySet>,
    pub(super) active: Rc<ProxySet>,
    pub(super) ip4: Rc<ProxySet>,
    pub(super) access_points: Rc<ProxySet>,
    pub(super) profiles: Rc<ProxySet>,
}

impl Kinds {
    /// Each kind calls `refresh` when its objects change; a new profile also calls `on_profile`.
    pub(super) fn new(bus: &Bus, refresh: &Rc<dyn Fn()>, on_profile: Hook) -> Self {
        let objects = |iface| ProxySet::new(bus.clone(), NAME, iface, refresh.clone());
        Self {
            devices: objects("org.freedesktop.NetworkManager.Device"),
            wireless: objects("org.freedesktop.NetworkManager.Device.Wireless"),
            active: objects("org.freedesktop.NetworkManager.Connection.Active"),
            ip4: objects("org.freedesktop.NetworkManager.IP4Config"),
            access_points: objects("org.freedesktop.NetworkManager.AccessPoint"),
            profiles: ProxySet::with_hook(
                bus.clone(),
                NAME,
                "org.freedesktop.NetworkManager.Settings.Connection",
                refresh.clone(),
                Some(on_profile),
            ),
        }
    }

    pub(super) fn all(&self) -> [&Rc<ProxySet>; 6] {
        [
            &self.devices,
            &self.wireless,
            &self.active,
            &self.ip4,
            &self.access_points,
            &self.profiles,
        ]
    }
}
