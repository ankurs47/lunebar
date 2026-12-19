use std::future::Future;

use gtk::gio::prelude::*;
use gtk::{gio, glib};

/// A task on the main context and the `Cancellable` its GIO calls were given: dropping or
/// replacing the guard aborts the task and cancels the calls, so what the task was waiting for
/// stops with its owner. A task mustn't drop its own guard, which would stop it at its next wait:
/// when it is done it calls `detach` on it.
pub struct Task {
    handle: Option<glib::JoinHandle<()>>,
    cancel: gio::Cancellable,
}

impl Task {
    /// Runs the future `make` builds, given the cancellable to pass to the calls it makes.
    pub fn spawn<F: Future<Output = ()> + 'static>(
        make: impl FnOnce(gio::Cancellable) -> F,
    ) -> Self {
        let cancel = gio::Cancellable::new();
        Self { handle: Some(glib::spawn_future_local(make(cancel.clone()))), cancel }
    }

    /// Lets go of the task without stopping it: for the task itself to call, once it is done.
    pub fn detach(mut self) {
        self.handle = None;
    }
}

impl Drop for Task {
    fn drop(&mut self) {
        if let Some(handle) = self.handle.take() {
            self.cancel.cancel();
            handle.abort();
        }
    }
}

#[cfg(test)]
mod tests {
    use std::cell::{Cell, RefCell};
    use std::rc::Rc;
    use std::time::{Duration, Instant};

    use super::*;
    use crate::testing::{on_main_context, run_until};

    #[test]
    fn dropping_cancels_the_calls_and_stops_the_task() {
        on_main_context(|| {
            let given = Rc::new(RefCell::new(None));
            let (waiting, finished) = (given.clone(), Rc::new(Cell::new(false)));
            let after = finished.clone();
            let task = Task::spawn(|cancel| async move {
                waiting.replace(Some(cancel));
                glib::timeout_future(Duration::from_millis(50)).await;
                after.set(true);
            });
            assert!(run_until(|| given.borrow().is_some()));
            let cancel = given.take().expect("the cancellable");
            assert!(!cancel.is_cancelled());
            drop(task);
            assert!(cancel.is_cancelled());
            let end = Instant::now() + Duration::from_millis(150);
            run_until(|| Instant::now() > end);
            assert!(!finished.get(), "the task stopped");
        });
    }
}
