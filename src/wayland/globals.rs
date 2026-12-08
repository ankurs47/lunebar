// The registry probe (capabilities.md, "Static"): the globals the compositor announces in the
// first round trip. Later globals are ignored until the next restart.
use std::sync::Mutex;

use wayland_client::protocol::wl_callback::WlCallback;
use wayland_client::protocol::wl_registry::{self, WlRegistry};
use wayland_client::{Connection, Dispatch, Proxy};

use super::{Pump, Synced};

/// A global the compositor announced: its registry name, interface and version.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Global {
    pub name: u32,
    pub interface: String,
    pub version: u32,
}

#[derive(Clone, Debug, Default)]
pub struct Globals(pub Vec<Global>);

impl Globals {
    pub fn find(&self, interface: &str) -> Option<&Global> {
        self.0.iter().find(|g| g.interface == interface)
    }

    pub fn has(&self, interface: &str) -> bool {
        self.find(interface).is_some()
    }
}

/// The registry's user data: the globals announced until the probe finished.
#[derive(Default)]
pub struct Probe(Mutex<(Vec<Global>, bool)>);

impl Probe {
    /// For a state's `Dispatch<WlRegistry, Probe>`.
    pub fn record(&self, event: wl_registry::Event) {
        if let wl_registry::Event::Global { name, interface, version } = event
            && let Ok(mut probe) = self.0.lock()
            && !probe.1
        {
            probe.0.push(Global { name, interface, version });
        }
    }

    fn finish(&self) -> Globals {
        let mut probe = self.0.lock().unwrap_or_else(|e| e.into_inner());
        probe.1 = true;
        Globals(std::mem::take(&mut probe.0))
    }
}

/// The registry on `pump`'s queue, and the globals it announced in the first round trip.
pub async fn probe<S>(pump: &Pump<S>) -> Result<(WlRegistry, Globals), String>
where
    S: Dispatch<WlRegistry, Probe> + Dispatch<WlCallback, Synced> + 'static,
{
    let connection = pump.connection();
    let (registry, synced) = pump.with(|_, handle| {
        let registry = connection.display().get_registry(handle, Probe::default());
        (registry, Synced::request(connection, handle))
    });
    synced.await.map_err(|_| "the registry probe was dropped".to_owned())?;
    let globals = registry.data::<Probe>().map(Probe::finish).unwrap_or_default();
    Ok((registry, globals))
}

/// The globals on `connection`, for a backend that binds none of them, probed on a queue of its
/// own. The registry can't be destroyed, so the queue lives as long as this does and takes the
/// registry's later events.
pub struct Registry {
    pub globals: Globals,
    _pump: Pump<Probing>,
}

impl Registry {
    pub async fn probe(connection: &Connection) -> Result<Self, String> {
        let pump = Pump::new(connection, Probing, |_| None::<()>, |()| {});
        let (_, globals) = probe(&pump).await?;
        Ok(Self { globals, _pump: pump })
    }
}

struct Probing;

crate::delegate_probe!(Probing);

/// The `Dispatch` impls `probe` needs on a backend's state: the registry's events recorded, the
/// sync callback answered.
#[macro_export]
macro_rules! delegate_probe {
    ($state:ty) => {
        impl
            wayland_client::Dispatch<
                wayland_client::protocol::wl_registry::WlRegistry,
                $crate::wayland::Probe,
            > for $state
        {
            fn event(
                _: &mut Self,
                _: &wayland_client::protocol::wl_registry::WlRegistry,
                event: wayland_client::protocol::wl_registry::Event,
                probe: &$crate::wayland::Probe,
                _: &wayland_client::Connection,
                _: &wayland_client::QueueHandle<Self>,
            ) {
                probe.record(event);
            }
        }

        impl
            wayland_client::Dispatch<
                wayland_client::protocol::wl_callback::WlCallback,
                $crate::wayland::Synced,
            > for $state
        {
            fn event(
                _: &mut Self,
                _: &wayland_client::protocol::wl_callback::WlCallback,
                event: wayland_client::protocol::wl_callback::Event,
                synced: &$crate::wayland::Synced,
                _: &wayland_client::Connection,
                _: &wayland_client::QueueHandle<Self>,
            ) {
                synced.answer(&event);
            }
        }
    };
}
