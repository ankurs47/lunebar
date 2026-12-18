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
pub mod lines;
pub mod pick;
pub mod pool;
pub mod secrets;
pub mod streams;
pub mod variant;
pub mod websocket;

use std::time::Duration;

use gtk::{gio, glib};

use crate::engine::HostError;

/// `operation`'s result, or a failure saying `timed_out` once `limit` passes first, or a
/// cancelled one once `cancel` (the owner's token) is. Dropping `operation` cancels its GIO call;
/// `cancel` itself is never touched.
pub async fn within<T, E: Into<HostError>>(
    limit: Duration,
    cancel: &gio::Cancellable,
    operation: impl Future<Output = Result<T, E>>,
    timed_out: impl FnOnce() -> String,
) -> Result<T, HostError> {
    let cancellable = gio::CancellableFuture::new(operation, cancel.clone());
    match glib::future_with_timeout(limit, cancellable).await {
        Ok(Ok(result)) => result.map_err(Into::into),
        Ok(Err(_)) => Err(HostError::cancelled()),
        Err(_) => Err(HostError::failed(timed_out())),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::on_main_context;
    use gtk::gio::prelude::*;

    #[test]
    fn within_passes_results_through_and_names_a_timeout() {
        on_main_context(|| {
            let context = glib::MainContext::default();
            let cancel = gio::Cancellable::new();
            let quick = std::future::ready(Ok::<_, HostError>(1));
            let one = context.block_on(within(Duration::from_secs(1), &cancel, quick, String::new));
            assert_eq!(one, Ok(1));
            let never = std::future::pending::<Result<(), HostError>>();
            let late = context.block_on(within(Duration::ZERO, &cancel, never, || "slow".into()));
            assert_eq!(late.map_err(|e| e.message), Err("slow".to_owned()));
            assert!(!cancel.is_cancelled(), "a timeout leaves the owner's token alone");
        });
    }

    #[test]
    fn within_stops_when_the_owner_is_cancelled() {
        on_main_context(|| {
            let cancel = gio::Cancellable::new();
            cancel.cancel();
            let never = std::future::pending::<Result<(), HostError>>();
            let result = glib::MainContext::default().block_on(within(
                Duration::from_secs(60),
                &cancel,
                never,
                String::new,
            ));
            assert_eq!(result.map_err(|e| e.kind), Err(crate::engine::ErrorKind::Cancelled));
        });
    }
}
