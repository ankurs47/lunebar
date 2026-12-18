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

use gtk::glib;

use crate::engine::HostError;

/// `operation`'s result, or a failure saying `timed_out` once `limit` passes first.
pub async fn within<T, E: Into<HostError>>(
    limit: Duration,
    operation: impl Future<Output = Result<T, E>>,
    timed_out: impl FnOnce() -> String,
) -> Result<T, HostError> {
    match glib::future_with_timeout(limit, operation).await {
        Ok(result) => result.map_err(Into::into),
        Err(_) => Err(HostError::failed(timed_out())),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::on_main_context;

    #[test]
    fn within_passes_results_through_and_names_a_timeout() {
        on_main_context(|| {
            let context = glib::MainContext::default();
            let quick = std::future::ready(Ok::<_, HostError>(1));
            assert_eq!(context.block_on(within(Duration::from_secs(1), quick, String::new)), Ok(1));
            let never = std::future::pending::<Result<(), HostError>>();
            let late = context.block_on(within(Duration::ZERO, never, || "slow".into()));
            assert_eq!(late.map_err(|e| e.message), Err("slow".to_owned()));
        });
    }
}
