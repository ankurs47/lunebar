// The registry probe (capabilities.md, "Static"): the globals the compositor announces in the
// first round trip. Later globals are ignored until the next restart.
use std::sync::Mutex;
use std::time::Duration;

use futures_channel::oneshot;
use gtk::glib;
use wayland_client::protocol::wl_callback::WlCallback;
use wayland_client::protocol::wl_registry::{self, WlRegistry};
use wayland_client::{Connection, Dispatch, Proxy};

use super::{Pump, Synced};

/// How long the first round trip may take before the probe gives up.
const PROBE_TIMEOUT: Duration = Duration::from_secs(5);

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
    answered_within(PROBE_TIMEOUT, synced).await?;
    let globals = registry.data::<Probe>().map(Probe::finish).unwrap_or_default();
    Ok((registry, globals))
}

/// Waits for the compositor's sync answer, so a stalled compositor can't hang the caller.
async fn answered_within(timeout: Duration, synced: oneshot::Receiver<()>) -> Result<(), String> {
    match glib::future_with_timeout(timeout, synced).await {
        Ok(Ok(())) => Ok(()),
        Ok(Err(_)) => Err("the registry probe was dropped".to_owned()),
        Err(_) => Err(format!("the compositor didn't answer the registry probe in {timeout:?}")),
    }
}

/// The globals on `connection`, probed once on a queue of its own, and the registry to bind them
/// from (a bind may name any queue). The registry can't be destroyed, so the queue lives as long
/// as this does and takes the registry's later events.
pub struct Registry {
    pub globals: Globals,
    pub proxy: WlRegistry,
    pump: Pump<Probing>,
}

impl Registry {
    pub async fn probe(connection: &Connection) -> Result<Self, String> {
        let pump = Pump::new(connection, Probing, |_| None::<()>, |()| {});
        let (proxy, globals) = probe(&pump).await?;
        Ok(Self { globals, proxy, pump })
    }

    pub fn connection(&self) -> &Connection {
        self.pump.connection()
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
                $crate::platform::wayland::Probe,
            > for $state
        {
            fn event(
                _: &mut Self,
                _: &wayland_client::protocol::wl_registry::WlRegistry,
                event: wayland_client::protocol::wl_registry::Event,
                probe: &$crate::platform::wayland::Probe,
                _: &wayland_client::Connection,
                _: &wayland_client::QueueHandle<Self>,
            ) {
                probe.record(event);
            }
        }

        impl
            wayland_client::Dispatch<
                wayland_client::protocol::wl_callback::WlCallback,
                $crate::platform::wayland::Synced,
            > for $state
        {
            fn event(
                _: &mut Self,
                _: &wayland_client::protocol::wl_callback::WlCallback,
                event: wayland_client::protocol::wl_callback::Event,
                synced: &$crate::platform::wayland::Synced,
                _: &wayland_client::Connection,
                _: &wayland_client::QueueHandle<Self>,
            ) {
                synced.answer(&event);
            }
        }
    };
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::{block_on, on_main_context};

    const SHORT: Duration = Duration::from_millis(30);

    #[test]
    fn a_sync_that_never_answers_times_out() {
        on_main_context(|| {
            let (_sender, receiver) = oneshot::channel();
            let result = block_on(answered_within(SHORT, receiver));
            assert!(result.is_err_and(|e| e.contains("didn't answer")));
        });
    }

    #[test]
    fn an_answered_sync_passes() {
        on_main_context(|| {
            let (sender, receiver) = oneshot::channel();
            sender.send(()).ok();
            assert_eq!(block_on(answered_within(SHORT, receiver)), Ok(()));
        });
    }

    #[test]
    fn a_dropped_sync_is_an_error() {
        on_main_context(|| {
            let (sender, receiver) = oneshot::channel::<()>();
            drop(sender);
            let result = block_on(answered_within(SHORT, receiver));
            assert!(result.is_err_and(|e| e.contains("dropped")));
        });
    }
}
