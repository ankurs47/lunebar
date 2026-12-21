// Host functions and the Rust work behind `bar.*` (architecture.md, "The bridge").
pub mod dbus;
mod error;
pub mod files;
pub mod net;
pub mod pick;
pub mod secrets;

use std::time::Duration;

use gtk::gio;

use crate::platform::io::Interrupt;
use crate::value::HostError;

/// `io::within` with the host's error: a timeout is a failure saying so, a cancel is cancelled.
pub async fn within<T, E: Into<HostError>>(
    limit: Duration,
    cancel: &gio::Cancellable,
    operation: impl Future<Output = Result<T, E>>,
    timed_out: impl FnOnce() -> String,
) -> Result<T, HostError> {
    crate::platform::io::within(limit, cancel, operation, timed_out).await
}

impl From<Interrupt> for HostError {
    fn from(interrupt: Interrupt) -> Self {
        match interrupt {
            Interrupt::TimedOut(message) => Self::failed(message),
            Interrupt::Cancelled => Self::cancelled(),
        }
    }
}
