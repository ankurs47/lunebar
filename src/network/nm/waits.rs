// Requests whose outcome comes later: a request made before the connection is ready waits for it
// (5 s), an activation waits for its active connection to finish activating or fail (60 s), and a
// scan waits for a device's `LastScan` to move (15 s, then its results are what they are). Every
// refresh checks the waits against the new model.
use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};
use std::time::Duration;

use futures_channel::oneshot;
use gtk::glib;

use super::super::convert::{self, Model};

const READY_WITHIN: Duration = Duration::from_secs(5);
const ACTIVATED_WITHIN: Duration = Duration::from_secs(60);
const SCANNED_WITHIN: Duration = Duration::from_secs(15);

// NMActiveConnectionState.
const ACTIVATED: u32 = 2;
const DEACTIVATED: u32 = 4;

pub enum Until {
    /// The active connection at `path` is activated; `seen` once it was listed.
    Activated { path: String, seen: bool },
    /// A Wi-Fi device's `LastScan` passed `before`.
    Scanned { before: i64 },
}

struct Wait {
    id: u64,
    until: Until,
    done: oneshot::Sender<Result<(), String>>,
    timeout: glib::SourceId,
}

type List = Rc<RefCell<Vec<Wait>>>;

/// A request waiting for the connection, and its timeout.
struct Ready {
    id: u64,
    done: oneshot::Sender<()>,
    timeout: glib::SourceId,
}

#[derive(Default)]
pub struct Waits {
    ready: Rc<RefCell<Vec<Ready>>>,
    waits: List,
    next: Cell<u64>,
}

impl Waits {
    fn next_id(&self) -> u64 {
        self.next.set(self.next.get() + 1);
        self.next.get()
    }

    /// Resolves once `connected` is called, or fails after 5 s.
    pub fn ready(&self) -> impl Future<Output = Result<(), String>> + 'static {
        let (id, (done, receiver)) = (self.next_id(), oneshot::channel());
        let ready = Rc::downgrade(&self.ready);
        // Dropping its sender fails the receiver.
        let timeout = glib::timeout_add_local_once(READY_WITHIN, move || {
            if let Some(ready) = ready.upgrade() {
                ready.borrow_mut().retain(|r| r.id != id);
            }
        });
        self.ready.borrow_mut().push(Ready { id, done, timeout });
        async move { receiver.await.map_err(|_| "NetworkManager isn't running".to_owned()) }
    }

    pub fn connected(&self) {
        for ready in self.ready.borrow_mut().drain(..) {
            ready.timeout.remove();
            let _ = ready.done.send(());
        }
    }

    /// Resolves when `until` holds (at once if `model` already settles it), or as its timeout
    /// says.
    pub fn until(
        &self,
        mut until: Until,
        model: &Model,
    ) -> impl Future<Output = Result<(), String>> + 'static {
        let (done, receiver) = oneshot::channel();
        match outcome(&mut until, model) {
            Some(result) => {
                let _ = done.send(result);
            }
            None => {
                let id = self.next_id();
                let (within, on_timeout) = match until {
                    Until::Activated { .. } => (ACTIVATED_WITHIN, Err("timed out".to_owned())),
                    Until::Scanned { .. } => (SCANNED_WITHIN, Ok(())),
                };
                let timeout = expire(Rc::downgrade(&self.waits), id, within, on_timeout);
                self.waits.borrow_mut().push(Wait { id, until, done, timeout });
            }
        }
        async move { receiver.await.unwrap_or_else(|_| Err("stopped".into())) }
    }

    /// Ends the waits the model settles.
    pub fn check(&self, model: &Model) {
        let mut waits = self.waits.borrow_mut();
        let mut kept = Vec::new();
        for mut wait in waits.drain(..) {
            match outcome(&mut wait.until, model) {
                Some(result) => {
                    wait.timeout.remove();
                    let _ = wait.done.send(result);
                }
                None => kept.push(wait),
            }
        }
        *waits = kept;
    }

    pub fn fail_all(&self, reason: &str) {
        for ready in self.ready.borrow_mut().drain(..) {
            ready.timeout.remove();
        }
        for wait in self.waits.borrow_mut().drain(..) {
            wait.timeout.remove();
            let _ = wait.done.send(Err(reason.to_owned()));
        }
    }
}

impl Drop for Waits {
    fn drop(&mut self) {
        self.fail_all("stopped");
    }
}

fn expire(
    waits: Weak<RefCell<Vec<Wait>>>,
    id: u64,
    within: Duration,
    result: Result<(), String>,
) -> glib::SourceId {
    glib::timeout_add_local_once(within, move || {
        let Some(waits) = waits.upgrade() else { return };
        let mut waits = waits.borrow_mut();
        if let Some(at) = waits.iter().position(|w| w.id == id) {
            let _ = waits.remove(at).done.send(result);
        }
    })
}

// How the wait ends, if the model settles it.
fn outcome(until: &mut Until, model: &Model) -> Option<Result<(), String>> {
    match until {
        Until::Activated { path, seen } => {
            let state =
                model.active.get(path.as_str()).and_then(|a| convert::get::<u32>(a, "State"));
            match state {
                Some(ACTIVATED) => Some(Ok(())),
                Some(DEACTIVATED) => Some(Err("couldn't connect".into())),
                Some(_) => {
                    *seen = true;
                    None
                }
                None if *seen => Some(Err("couldn't connect".into())),
                None => None,
            }
        }
        Until::Scanned { before } => (last_scan(model) > *before).then_some(Ok(())),
    }
}

/// The latest `LastScan` of the Wi-Fi devices (milliseconds since boot), or -1.
pub fn last_scan(model: &Model) -> i64 {
    model.wireless.values().filter_map(|w| convert::get::<i64>(w, "LastScan")).max().unwrap_or(-1)
}
