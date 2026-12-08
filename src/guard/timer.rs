// A GLib timeout owned by its holder: setting a new one or dropping the holder removes the old.
// A one-shot timeout forgets itself as it fires, so it's never removed twice.
use std::cell::RefCell;
use std::rc::Rc;
use std::time::Duration;

use gtk::glib;

#[derive(Default)]
pub struct Timer {
    id: Rc<RefCell<Option<glib::SourceId>>>,
}

impl Timer {
    /// Runs `f` once after `delay`, in place of what was set.
    pub fn once(&self, delay: Duration, f: impl FnOnce() + 'static) {
        self.stop();
        let slot = Rc::downgrade(&self.id);
        let id = glib::timeout_add_local_once(delay, move || {
            if let Some(slot) = slot.upgrade() {
                slot.take();
            }
            f();
        });
        self.id.replace(Some(id));
    }

    /// Runs `f` every `period`, in place of what was set.
    pub fn every(&self, period: Duration, f: impl Fn() + 'static) {
        self.stop();
        let id = glib::timeout_add_local(period, move || {
            f();
            glib::ControlFlow::Continue
        });
        self.id.replace(Some(id));
    }

    /// Whether a timeout is set and hasn't fired (a one-shot) or been stopped.
    pub fn is_pending(&self) -> bool {
        self.id.borrow().is_some()
    }

    pub fn stop(&self) {
        let id = self.id.take();
        if let Some(id) = id {
            id.remove();
        }
    }
}

impl Drop for Timer {
    fn drop(&mut self) {
        self.stop();
    }
}

#[cfg(test)]
mod tests {
    use std::cell::Cell;

    use super::*;
    use crate::testing::{on_main_context, run_until};

    #[test]
    fn a_one_shot_fires_once_and_forgets_itself() {
        on_main_context(|| {
            let timer = Timer::default();
            let fired = Rc::new(Cell::new(0));
            let counted = fired.clone();
            timer.once(Duration::ZERO, move || counted.set(counted.get() + 1));
            assert!(timer.is_pending());
            assert!(run_until(|| fired.get() == 1));
            assert!(!timer.is_pending());
            timer.stop();
        });
    }

    #[test]
    fn setting_again_or_dropping_removes_the_old_timeout() {
        on_main_context(|| {
            let fired = Rc::new(Cell::new(""));
            let timer = Timer::default();
            let first = fired.clone();
            timer.once(Duration::ZERO, move || first.set("first"));
            let second = fired.clone();
            timer.once(Duration::ZERO, move || second.set("second"));
            assert!(run_until(|| fired.get() == "second"));
            let dropped = fired.clone();
            let timer = Timer::default();
            timer.every(Duration::ZERO, move || dropped.set("dropped"));
            drop(timer);
            for _ in 0..50 {
                glib::MainContext::default().iteration(false);
            }
            assert_eq!(fired.get(), "second");
        });
    }
}
