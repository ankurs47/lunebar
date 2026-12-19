// A snapshot and its listener together: a backend holds its snapshot in a `State`, so a change
// notifies only if it changed something. A change made inside `deferring` (a backend's `follow`,
// which runs inside a reader's lease: a snapshot published there would land in the middle of that
// reader's computation) is told from the main loop instead, once.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use gtk::glib;

use super::Notifier;

#[derive(Default)]
pub struct State<S> {
    value: RefCell<S>,
    notifier: Rc<Notifier>,
    /// A notification waits for the main loop.
    pending: Rc<Cell<bool>>,
    deferring: Cell<u32>,
}

impl<S: Clone + PartialEq> State<S> {
    /// Calls `f` after each change, in place of the previous listener.
    pub fn listen(&self, f: Rc<dyn Fn()>) {
        self.notifier.listen(f);
    }

    pub fn get(&self) -> S {
        self.value.borrow().clone()
    }

    /// Makes `value` the snapshot and notifies, unless it is the one already; from the main loop
    /// inside `deferring`. Whether it changed.
    pub fn set(&self, value: S) -> bool {
        if *self.value.borrow() == value {
            return false;
        }
        self.value.replace(value);
        match self.deferring.get() {
            0 => self.notify_now(),
            _ => self.notify_later(),
        }
        true
    }

    /// Changes the snapshot with `f`, as `set` does. Whether it changed.
    pub fn update(&self, f: impl FnOnce(&mut S)) -> bool {
        let mut next = self.get();
        f(&mut next);
        self.set(next)
    }

    /// Runs `f`, in which changes are told from the main loop: the body of a `follow`.
    pub fn deferring<R>(&self, f: impl FnOnce() -> R) -> R {
        self.deferring.set(self.deferring.get() + 1);
        let result = f();
        self.deferring.set(self.deferring.get() - 1);
        result
    }

    // The listener hears the snapshot as it is, so a notification waiting for the loop is moot.
    fn notify_now(&self) {
        self.pending.set(false);
        self.notifier.notify();
    }

    // Holding the notifier weakly: dropping the state with a notification waiting tells no one.
    fn notify_later(&self) {
        if self.pending.replace(true) {
            return;
        }
        let (notifier, pending) = (Rc::downgrade(&self.notifier), self.pending.clone());
        glib::idle_add_local_once(move || {
            if let Some(notifier) = notifier.upgrade().filter(|_| pending.replace(false)) {
                notifier.notify();
            }
        });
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

    // Long enough for an idle callback that was going to run to have run.
    fn settle() {
        let end = std::time::Instant::now() + std::time::Duration::from_millis(50);
        run_until(|| std::time::Instant::now() > end);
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
    fn changes_while_deferring_are_read_at_once_and_told_once_from_the_loop() {
        on_main_context(|| {
            let state = State::<i32>::default();
            let calls = counted(&state);
            state.deferring(|| {
                state.set(1);
                state.set(2);
            });
            assert_eq!((state.get(), calls.get()), (2, 0), "read now, not yet told");
            assert!(run_until(|| calls.get() == 1));
            settle();
            assert_eq!(calls.get(), 1, "told once");
            state.deferring(|| state.set(3));
            assert!(run_until(|| calls.get() == 2));
        });
    }

    #[test]
    fn a_change_outside_deferring_while_one_waits_tells_the_listener_once() {
        on_main_context(|| {
            let state = State::<i32>::default();
            let calls = counted(&state);
            state.deferring(|| state.set(1));
            state.set(2);
            assert_eq!(calls.get(), 1, "told at once, with the snapshot as it is");
            settle();
            assert_eq!((calls.get(), state.get()), (1, 2), "the waiting one was moot");
        });
    }

    #[test]
    fn dropping_the_state_with_a_notification_waiting_tells_no_one() {
        on_main_context(|| {
            let state = State::<i32>::default();
            let calls = counted(&state);
            let listener = Rc::new(());
            let held = Rc::downgrade(&listener);
            state.listen(Rc::new({
                let (calls, listener) = (calls.clone(), listener);
                move || {
                    let _ = &listener;
                    calls.set(calls.get() + 1);
                }
            }));
            state.deferring(|| state.set(1));
            drop(state);
            assert!(held.upgrade().is_none(), "the listener is freed with the state");
            settle();
            assert_eq!(calls.get(), 0);
        });
    }
}
