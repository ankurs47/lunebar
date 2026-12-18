// Runtime I/O that knows nothing of the JS engine or the bridge (architecture.md, "Thread pool"):
// the worker pool, line-delimited streams, and the one way to bound a wait. Everything else may
// use it; it uses none of them.
pub mod lines;
pub mod pool;
pub mod streams;

use std::time::Duration;

use gtk::{gio, glib};

/// Why a bounded wait ended without a result.
#[derive(Debug, PartialEq)]
pub enum Interrupt {
    /// The limit passed first, with the message saying what was waited for.
    TimedOut(String),
    /// The owner's token was cancelled.
    Cancelled,
}

/// `operation`'s result, or the `Interrupt` that ended the wait: `timed_out` names a timeout once
/// `limit` passes, `Cancelled` follows `cancel` (the owner's token). Dropping `operation` cancels
/// its GIO call; `cancel` itself is never touched.
pub async fn within<T, E, F>(
    limit: Duration,
    cancel: &gio::Cancellable,
    operation: impl Future<Output = Result<T, E>>,
    timed_out: impl FnOnce() -> String,
) -> Result<T, F>
where
    E: Into<F>,
    F: From<Interrupt>,
{
    let cancellable = gio::CancellableFuture::new(operation, cancel.clone());
    match glib::future_with_timeout(limit, cancellable).await {
        Ok(Ok(result)) => result.map_err(Into::into),
        Ok(Err(_)) => Err(Interrupt::Cancelled.into()),
        Err(_) => Err(Interrupt::TimedOut(timed_out()).into()),
    }
}

impl From<Interrupt> for glib::Error {
    fn from(interrupt: Interrupt) -> Self {
        match interrupt {
            Interrupt::TimedOut(message) => Self::new(gio::IOErrorEnum::TimedOut, &message),
            Interrupt::Cancelled => Self::new(gio::IOErrorEnum::Cancelled, "cancelled"),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::on_main_context;
    use gtk::gio::prelude::*;

    #[derive(Debug, PartialEq)]
    enum Failure {
        Interrupted(Interrupt),
        Own,
    }

    impl From<Interrupt> for Failure {
        fn from(interrupt: Interrupt) -> Self {
            Self::Interrupted(interrupt)
        }
    }

    fn wait<T>(
        limit: Duration,
        cancel: &gio::Cancellable,
        operation: impl Future<Output = Result<T, Failure>>,
    ) -> Result<T, Failure> {
        let waiting = within(limit, cancel, operation, || "slow".into());
        glib::MainContext::default().block_on(waiting)
    }

    #[test]
    fn a_result_passes_through() {
        on_main_context(|| {
            let cancel = gio::Cancellable::new();
            let quick = std::future::ready(Ok::<_, Failure>(1));
            assert_eq!(wait(Duration::from_secs(1), &cancel, quick), Ok(1));
            let failing = std::future::ready(Err::<(), _>(Failure::Own));
            assert_eq!(wait(Duration::from_secs(1), &cancel, failing), Err(Failure::Own));
        });
    }

    #[test]
    fn a_timeout_is_named_and_leaves_the_owners_token_alone() {
        on_main_context(|| {
            let cancel = gio::Cancellable::new();
            let never = std::future::pending::<Result<(), Failure>>();
            let late = wait(Duration::ZERO, &cancel, never);
            assert_eq!(late, Err(Failure::Interrupted(Interrupt::TimedOut("slow".into()))));
            assert!(!cancel.is_cancelled());
        });
    }

    #[test]
    fn a_cancelled_owner_ends_the_wait() {
        on_main_context(|| {
            let cancel = gio::Cancellable::new();
            cancel.cancel();
            let never = std::future::pending::<Result<(), Failure>>();
            let result = wait(Duration::from_secs(60), &cancel, never);
            assert_eq!(result, Err(Failure::Interrupted(Interrupt::Cancelled)));
        });
    }
}
