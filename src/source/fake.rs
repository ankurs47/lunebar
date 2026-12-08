// A source for tests and `lunebar --test`: the test sets the snapshot and reads back what was
// followed and asked for. Each domain's fake adds how a request changes the snapshot.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use super::{Notifier, Source};

pub struct FakeSource<S, F = (), R = ()> {
    snapshot: RefCell<S>,
    follow: Cell<F>,
    requests: RefCell<Vec<R>>,
    notifier: Notifier,
}

impl<S: Default, F: Default, R> Default for FakeSource<S, F, R> {
    fn default() -> Self {
        Self {
            snapshot: RefCell::default(),
            follow: Cell::default(),
            requests: RefCell::default(),
            notifier: Notifier::default(),
        }
    }
}

impl<S, F: Copy, R> FakeSource<S, F, R> {
    /// Replaces the snapshot, as if the daemon sent it.
    pub fn set(&self, snapshot: S) {
        *self.snapshot.borrow_mut() = snapshot;
        self.notifier.notify();
    }

    /// Changes the snapshot with `f`, as if the daemon confirmed a request.
    pub fn update<T>(&self, f: impl FnOnce(&mut S) -> T) -> T {
        let result = f(&mut self.snapshot.borrow_mut());
        self.notifier.notify();
        result
    }

    pub fn following(&self) -> F {
        self.follow.get()
    }

    pub fn record(&self, request: R) {
        self.requests.borrow_mut().push(request);
    }

    /// The requests recorded since the last call, oldest first.
    pub fn take_requests(&self) -> Vec<R> {
        self.requests.take()
    }
}

impl<S: Clone + Default, F: Copy + Default, R> Source for FakeSource<S, F, R> {
    type Snapshot = S;
    type Follow = F;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.notifier.listen(on_change);
    }

    fn follow(&self, follow: F) {
        self.follow.set(follow);
    }

    fn snapshot(&self) -> S {
        self.snapshot.borrow().clone()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn set_and_update_notify_and_requests_are_taken_once() {
        let fake = FakeSource::<u32, bool, &str>::default();
        let calls = Rc::new(Cell::new(0));
        let counted = calls.clone();
        fake.listen(Rc::new(move || counted.set(counted.get() + 1)));
        fake.set(1);
        assert_eq!(fake.update(|s| std::mem::replace(s, 2)), 1);
        assert_eq!((fake.snapshot(), calls.get()), (2, 2));
        fake.follow(true);
        assert!(fake.following());
        fake.record("a");
        assert_eq!(fake.take_requests(), ["a"]);
        assert!(fake.take_requests().is_empty());
    }
}
