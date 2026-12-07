// The NetworkManager objects the backend follows, one `Objects` per interface.
use std::rc::Rc;

use super::objects::{Hook, Objects};

/// One kind of object per interface.
pub(super) struct Kinds {
    pub(super) devices: Rc<Objects>,
    pub(super) wireless: Rc<Objects>,
    pub(super) active: Rc<Objects>,
    pub(super) ip4: Rc<Objects>,
    pub(super) access_points: Rc<Objects>,
    pub(super) profiles: Rc<Objects>,
}

impl Kinds {
    /// Each kind calls `refresh` when its objects change; a new profile also calls `on_profile`.
    pub(super) fn new(refresh: &Rc<dyn Fn()>, on_profile: Hook) -> Self {
        let objects = |iface| Objects::new(iface, refresh.clone());
        Self {
            devices: objects("org.freedesktop.NetworkManager.Device"),
            wireless: objects("org.freedesktop.NetworkManager.Device.Wireless"),
            active: objects("org.freedesktop.NetworkManager.Connection.Active"),
            ip4: objects("org.freedesktop.NetworkManager.IP4Config"),
            access_points: objects("org.freedesktop.NetworkManager.AccessPoint"),
            profiles: Objects::with_hook(
                "org.freedesktop.NetworkManager.Settings.Connection",
                refresh.clone(),
                Some(on_profile),
            ),
        }
    }

    pub(super) fn all(&self) -> [&Rc<Objects>; 6] {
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
