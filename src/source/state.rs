// A snapshot and its listener together: a backend holds its snapshot in a `State`, so a change
// notifies only if it changed something, and one made while a reader is computing (inside
// `follow`) is told from the main loop instead.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use gtk::glib;

use super::Notifier;

#[derive(Default)]
pub struct State<S> {
    value: RefCell<S>,
    notifier: Rc<Notifier>,
    pending: Rc<Cell<bool>>,
}

impl<S: Clone + PartialEq> State<S> {
    /// Calls `f` after each change, in place of the previous listener.
    pub fn listen(&self, f: Rc<dyn Fn()>) {
        self.notifier.listen(f);
    }

    pub fn get(&self) -> S {
        self.value.borrow().clone()
    }

    /// Makes `value` the snapshot and notifies, unless it is the one already. Whether it changed.
    pub fn set(&self, value: S) -> bool {
        let changed = *self.value.borrow() != value;
        if changed {
            self.value.replace(value);
            self.notifier.notify();
        }
        changed
    }

    /// Changes the snapshot with `f` and notifies if that changed it. Whether it did.
    pub fn update(&self, f: impl FnOnce(&mut S)) -> bool {
        let mut next = self.get();
        f(&mut next);
        self.set(next)
    }

    /// As `set`, but the listener hears of it from the main loop: for a change `follow` makes,
    /// which a reader's lease is running, and a snapshot published there would land in the middle
    /// of that reader's computation. Changes before it runs tell the listener once.
    pub fn set_later(&self, value: S) {
        if *self.value.borrow() == value {
            return;
        }
        self.value.replace(value);
        if !self.pending.replace(true) {
            let (notifier, pending) = (self.notifier.clone(), self.pending.clone());
            glib::idle_add_local_once(move || {
                pending.set(false);
                notifier.notify();
            });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::{on_main_context, run_until};

    fn counted(state: &State<i32>) -> Rc<Cell<u32>> {
        let calls = Rc::new(Cell::new(0));
        let counted = calls.clone();
        state.listen(Rc::new(move || counted.set(counted.get() + 1)));
        calls
    }

    #[test]
    fn an_equal_value_notifies_nothing() {
        let state = State::<i32>::default();
        let calls = counted(&state);
        assert!(state.set(1));
        assert!(!state.set(1));
        assert!(state.update(|v| *v += 1));
        assert!(!state.update(|_| {}));
        assert_eq!((state.get(), calls.get()), (2, 2));
    }

    #[test]
    fn a_later_change_is_read_at_once_and_told_once_from_the_loop() {
        on_main_context(|| {
            let state = State::<i32>::default();
            let calls = counted(&state);
            state.set_later(1);
            state.set_later(2);
            assert_eq!((state.get(), calls.get()), (2, 0), "read now, not yet told");
            assert!(run_until(|| calls.get() == 1));
            state.set_later(2);
            state.set_later(3);
            assert!(run_until(|| calls.get() == 2));
            assert_eq!(state.get(), 3);
        });
    }
}
