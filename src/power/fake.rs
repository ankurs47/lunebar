// A power backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and asked for. A profile asked for is applied, as the daemon would confirm it.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use super::{Backend, Snapshot};
use crate::engine::Value;

#[derive(Default)]
pub struct Fake {
    snapshot: RefCell<Snapshot>,
    follow: Cell<bool>,
    requests: RefCell<Vec<String>>,
    on_change: RefCell<Option<Rc<dyn Fn()>>>,
}

impl Fake {
    /// Replaces the snapshot, as if the daemons sent it.
    pub fn set(&self, snapshot: Snapshot) {
        *self.snapshot.borrow_mut() = snapshot;
        let on_change = self.on_change.borrow().clone();
        if let Some(f) = on_change {
            f();
        }
    }

    pub fn following(&self) -> bool {
        self.follow.get()
    }

    /// The profiles asked for since the last call, oldest first.
    pub fn take_requests(&self) -> Vec<String> {
        self.requests.take()
    }
}

impl Backend for Fake {
    fn listen(&self, on_change: Rc<dyn Fn()>) {
        *self.on_change.borrow_mut() = Some(on_change);
    }

    fn follow(&self, follow: bool) {
        self.follow.set(follow);
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.borrow().clone()
    }

    fn set_profile(&self, profile: &str, done: Box<dyn FnOnce(bool)>) {
        self.requests.borrow_mut().push(profile.to_owned());
        let snapshot = Snapshot { profile: Some(profile.to_owned()), ..self.snapshot() };
        self.set(snapshot);
        done(true);
    }
}

/// A snapshot from a test's plain object: `{ logind, profile, profiles, degraded }`.
pub fn snapshot_of(v: &Value) -> Snapshot {
    let string = |key| v.get(key).as_str().map(str::to_owned);
    let profiles = match v.get("profiles") {
        Value::Array(items) => items.iter().filter_map(Value::as_str).map(str::to_owned).collect(),
        _ => Vec::new(),
    };
    Snapshot {
        logind: v.get("logind").as_bool().unwrap_or(true),
        profile: string("profile"),
        profiles,
        degraded: string("degraded"),
    }
}
