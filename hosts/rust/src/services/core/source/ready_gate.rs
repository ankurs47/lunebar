// Requests made before a backend's connection is ready wait at a gate: they go through once it
// opens, or fail when their time is up or the gate closes. Every backend that connects in the
// background uses one, so each waits the same way.
use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};
use std::time::Duration;

use futures_channel::oneshot;

use crate::platform::guard::Timer;

/// A request waiting at the gate, and its timeout. Dropping either ends its timeout.
struct Waiter {
    id: u64,
    go: oneshot::Sender<Result<(), String>>,
    _timeout: Timer,
}

type Waiting = Rc<RefCell<Vec<Waiter>>>;

pub struct ReadyGate {
    open: Cell<bool>,
    /// Why every request fails at once, until the gate opens: set by `fail`.
    failed: RefCell<Option<String>>,
    waiting: Waiting,
    next: Cell<u64>,
    within: Duration,
    /// What a request that waited too long is told.
    unavailable: &'static str,
}

impl ReadyGate {
    /// A closed gate: a request waits `within` for it, then fails with `unavailable`.
    pub fn new(within: Duration, unavailable: &'static str) -> Self {
        Self {
            open: Cell::new(false),
            failed: RefCell::default(),
            waiting: Waiting::default(),
            next: Cell::new(0),
            within,
            unavailable,
        }
    }

    #[cfg(test)]
    pub fn is_open(&self) -> bool {
        self.open.get()
    }

    /// Lets the waiting requests through, and those after them until `close`.
    pub fn open(&self) {
        self.open.set(true);
        self.failed.take();
        // Outside the borrow: a sent request may wake a task that waits again.
        let waiting = std::mem::take(&mut *self.waiting.borrow_mut());
        for waiter in waiting {
            let _ = waiter.go.send(Ok(()));
        }
    }

    /// Shuts the gate: the waiting requests fail with `reason`, and later ones wait again (even
    /// after a `fail`).
    pub fn close(&self, reason: &str) {
        self.open.set(false);
        self.failed.take();
        let waiting = std::mem::take(&mut *self.waiting.borrow_mut());
        for waiter in waiting {
            let _ = waiter.go.send(Err(reason.to_owned()));
        }
    }

    /// Shuts the gate for good until it opens: the waiting requests fail with `reason`, and so do
    /// later ones, at once, instead of waiting out their time for a connection that isn't coming.
    pub fn fail(&self, reason: &str) {
        self.close(reason);
        self.failed.replace(Some(reason.to_owned()));
    }

    /// Why the gate was failed, until it opens or closes.
    #[cfg(test)]
    pub(crate) fn failure(&self) -> Option<String> {
        self.failed.borrow().clone()
    }

    /// Resolves at once when the gate is open, else when it opens, or fails after its time.
    pub fn wait(&self) -> impl Future<Output = Result<(), String>> + use<> {
        let (go, receiver) = oneshot::channel();
        if self.open.get() {
            let _ = go.send(Ok(()));
        } else if let Some(reason) = self.failed.borrow().as_ref() {
            let _ = go.send(Err(reason.clone()));
        } else {
            self.enqueue(go);
        }
        let unavailable = self.unavailable;
        async move { receiver.await.unwrap_or_else(|_| Err(unavailable.to_owned())) }
    }

    fn enqueue(&self, go: oneshot::Sender<Result<(), String>>) {
        let id = self.next.get();
        self.next.set(id + 1);
        let (waiting, unavailable) = (Rc::downgrade(&self.waiting), self.unavailable);
        let timeout = Timer::default();
        timeout.once(self.within, move || expire(&waiting, id, unavailable));
        self.waiting.borrow_mut().push(Waiter { id, go, _timeout: timeout });
    }
}

fn expire(waiting: &Weak<RefCell<Vec<Waiter>>>, id: u64, unavailable: &str) {
    let Some(waiting) = waiting.upgrade() else { return };
    let waiter = {
        let mut waiting = waiting.borrow_mut();
        waiting.iter().position(|w| w.id == id).map(|at| waiting.remove(at))
    };
    if let Some(waiter) = waiter {
        let _ = waiter.go.send(Err(unavailable.to_owned()));
    }
}

impl Drop for ReadyGate {
    fn drop(&mut self) {
        self.close(self.unavailable);
    }
}

#[cfg(test)]
mod tests {
    use futures_util::FutureExt;
    use gtk::glib;

    use super::*;
    use crate::testing::{on_main_context, run_until};

    fn gate() -> ReadyGate {
        ReadyGate::new(Duration::from_millis(50), "not ready")
    }

    #[test]
    fn waiters_go_through_when_it_opens_and_later_ones_at_once() {
        on_main_context(|| {
            let gate = gate();
            let (first, second) = (gate.wait(), gate.wait());
            gate.open();
            assert_eq!(first.now_or_never(), Some(Ok(())));
            assert_eq!(second.now_or_never(), Some(Ok(())));
            assert_eq!(gate.wait().now_or_never(), Some(Ok(())));
            assert!(gate.is_open());
        });
    }

    #[test]
    fn closing_fails_the_waiters_with_the_reason_and_closes_the_gate() {
        on_main_context(|| {
            let gate = gate();
            gate.open();
            gate.close("gone");
            assert!(!gate.is_open());
            let waiting = gate.wait();
            gate.close("gone again");
            assert_eq!(waiting.now_or_never(), Some(Err("gone again".to_owned())));
        });
    }

    #[test]
    fn a_waiter_fails_when_its_time_is_up_and_the_others_still_wait() {
        on_main_context(|| {
            let gate = gate();
            let timed_out = Rc::new(RefCell::new(None));
            let slot = timed_out.clone();
            let waiting = gate.wait();
            glib::spawn_future_local(async move {
                *slot.borrow_mut() = Some(waiting.await);
            });
            assert!(run_until(|| timed_out.borrow().is_some()));
            assert_eq!(timed_out.take(), Some(Err("not ready".to_owned())));
            let after = gate.wait();
            gate.open();
            assert_eq!(after.now_or_never(), Some(Ok(())), "an expired waiter left no residue");
            assert!(gate.waiting.borrow().is_empty(), "no waiter or timeout is left");
        });
    }

    #[test]
    fn a_failed_gate_fails_later_requests_at_once_until_it_opens() {
        on_main_context(|| {
            let gate = gate();
            let waiting = gate.wait();
            gate.fail("no daemon");
            assert_eq!(waiting.now_or_never(), Some(Err("no daemon".to_owned())));
            assert_eq!(gate.wait().now_or_never(), Some(Err("no daemon".to_owned())));
            gate.open();
            assert_eq!(gate.wait().now_or_never(), Some(Ok(())));
        });
    }
    #[test]
    fn opening_and_dropping_free_the_waiters_and_their_timeouts() {
        on_main_context(|| {
            let gate = gate();
            let _waiting = gate.wait();
            assert_eq!(gate.waiting.borrow().len(), 1);
            gate.open();
            assert!(gate.waiting.borrow().is_empty(), "the timeout went with the waiter");
            gate.close("closed");
            let _again = gate.wait();
            let weak = Rc::downgrade(&gate.waiting);
            drop(gate);
            assert!(weak.upgrade().is_none(), "the gate and what it held are freed");
        });
    }

    #[test]
    fn dropping_the_gate_fails_the_waiters() {
        on_main_context(|| {
            let gate = gate();
            let waiting = gate.wait();
            drop(gate);
            assert_eq!(waiting.now_or_never(), Some(Err("not ready".to_owned())));
        });
    }
}
