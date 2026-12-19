use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::future::Future;
use std::rc::Rc;

use gtk::gio;

use super::Task;

/// The tasks an owner has running, each a `Task`: dropping the set aborts what is still running
/// and cancels the calls it made, and a task that ends frees its own entry.
#[derive(Default)]
pub struct Tasks {
    running: Rc<RefCell<HashMap<u64, Task>>>,
    next: Cell<u64>,
}

impl Tasks {
    /// Runs the future `make` builds, given the cancellable to pass to the calls it makes.
    pub fn spawn<F: Future<Output = ()> + 'static>(
        &self,
        make: impl FnOnce(gio::Cancellable) -> F + 'static,
    ) {
        let id = self.next.get();
        self.next.set(id + 1);
        let running = Rc::downgrade(&self.running);
        let task = Task::spawn(|cancel| async move {
            make(cancel).await;
            // Taken out of the set before it is let go, so ending doesn't abort the task itself.
            let ended = running.upgrade().and_then(|running| running.borrow_mut().remove(&id));
            if let Some(task) = ended {
                task.detach();
            }
        });
        self.running.borrow_mut().insert(id, task);
    }

    /// Aborts every task still running.
    pub fn abort_all(&self) {
        // Outside the borrow: a dropped task may hold a guard that ends another.
        let tasks = std::mem::take(&mut *self.running.borrow_mut());
        drop(tasks);
    }

    pub fn is_empty(&self) -> bool {
        self.running.borrow().is_empty()
    }
}

#[cfg(test)]
mod tests {
    use std::time::Duration;

    use gtk::glib;

    use super::*;
    use crate::testing::{on_main_context, run_until};

    // Long enough for a 30 ms task to have ended.
    fn settle() {
        let end = std::time::Instant::now() + Duration::from_millis(100);
        run_until(|| std::time::Instant::now() > end);
    }

    #[test]
    fn a_task_that_ends_frees_its_entry() {
        on_main_context(|| {
            let tasks = Tasks::default();
            let ran = Rc::new(Cell::new(false));
            let flag = ran.clone();
            tasks.spawn(|_| async move { flag.set(true) });
            assert!(run_until(|| ran.get() && tasks.is_empty()));
        });
    }

    #[test]
    fn dropping_the_set_aborts_what_is_running() {
        on_main_context(|| {
            let tasks = Tasks::default();
            let finished = Rc::new(Cell::new(false));
            let after = finished.clone();
            tasks.spawn(|_| async move {
                glib::timeout_future(Duration::from_millis(30)).await;
                after.set(true);
            });
            assert!(!tasks.is_empty());
            drop(tasks);
            settle();
            assert!(!finished.get(), "the task stopped");
        });
    }

    #[test]
    fn abort_all_stops_every_task_and_the_set_stays_usable() {
        on_main_context(|| {
            let tasks = Tasks::default();
            let finished = Rc::new(Cell::new(0));
            for _ in 0..2 {
                let after = finished.clone();
                tasks.spawn(|_| async move {
                    glib::timeout_future(Duration::from_millis(30)).await;
                    after.set(after.get() + 1);
                });
            }
            tasks.abort_all();
            assert!(tasks.is_empty());
            settle();
            assert_eq!(finished.get(), 0);
            let after = finished.clone();
            tasks.spawn(|_| async move { after.set(after.get() + 10) });
            assert!(run_until(|| finished.get() >= 10));
            assert_eq!(finished.get(), 10);
        });
    }
}
