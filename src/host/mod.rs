// Host functions and the Rust work behind `bar.*` (architecture.md, "The bridge").
pub mod buses;
pub mod dbus_objects;
pub mod dbus_proxy;
mod error;
pub mod fake_bus;
pub mod fake_object;
pub mod fake_server;
pub mod files;
pub mod frame_id;
pub mod http;
pub mod keyring;
pub mod pick;
pub mod secrets;
pub mod variant;
pub mod websocket;

use std::time::Duration;

use gtk::gio;

use crate::engine::HostError;
use crate::io::Interrupt;

/// `io::within` with the engine's error: a timeout is a failure saying so, a cancel is cancelled.
pub async fn within<T, E: Into<HostError>>(
    limit: Duration,
    cancel: &gio::Cancellable,
    operation: impl Future<Output = Result<T, E>>,
    timed_out: impl FnOnce() -> String,
) -> Result<T, HostError> {
    crate::io::within(limit, cancel, operation, timed_out).await
}

impl From<Interrupt> for HostError {
    fn from(interrupt: Interrupt) -> Self {
        match interrupt {
            Interrupt::TimedOut(message) => Self::failed(message),
            Interrupt::Cancelled => Self::cancelled(),
        }
    }
}
