// The one change listener a backend calls after each snapshot.
use std::cell::RefCell;
use std::rc::Rc;

#[derive(Default)]
pub struct Notifier {
    listener: RefCell<Option<Rc<dyn Fn()>>>,
}

impl Notifier {
    /// Calls `f` on each `notify()`, in place of the previous listener.
    pub fn listen(&self, f: Rc<dyn Fn()>) {
        *self.listener.borrow_mut() = Some(f);
    }

    pub fn notify(&self) {
        // Called outside the borrow: the listener reads the snapshot, and may replace itself.
        let listener = self.listener.borrow().clone();
        if let Some(f) = listener {
            f();
        }
    }
}

#[cfg(test)]
mod tests {
    use std::cell::Cell;

    use super::*;

    #[test]
    fn notify_calls_the_latest_listener() {
        let notifier = Notifier::default();
        notifier.notify();
        let calls = Rc::new(Cell::new(0));
        let counted = calls.clone();
        notifier.listen(Rc::new(move || counted.set(counted.get() + 1)));
        notifier.notify();
        notifier.listen(Rc::new(|| {}));
        notifier.notify();
        assert_eq!(calls.get(), 1);
    }

    #[test]
    fn a_listener_may_replace_itself() {
        let notifier = Rc::new(Notifier::default());
        let weak = Rc::downgrade(&notifier);
        notifier.listen(Rc::new(move || {
            if let Some(n) = weak.upgrade() {
                n.listen(Rc::new(|| {}));
            }
        }));
        notifier.notify();
        notifier.notify();
    }
}
