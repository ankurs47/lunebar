// What the NetworkManager backend holds only while followed: dropping it drops the proxies,
// timers and readings, abandons the roots being made, and fails the requests waiting at its gate
// or for an outcome.
use std::cell::{Cell, RefCell};

use super::READY_WITHIN;
use super::waits::Waits;
use crate::platform::dbus::WatchedProxy;
use crate::platform::guard::{Task, Tasks, Timer};
use crate::services::core::source::ReadyGate;

pub(super) struct Session {
    pub root: RefCell<Option<WatchedProxy>>,
    pub settings_root: RefCell<Option<WatchedProxy>>,
    /// Making the two roots.
    pub opening: Tasks,
    /// Open once the model is loaded: requests wait for it.
    pub ready: ReadyGate,
    pub waits: Waits,
    pub scan_timer: Timer,
    /// The networks feed started and hasn't scanned yet.
    pub first_scan: Cell<bool>,
    pub rates_timer: Timer,
    /// The counters being read, until the reading ends.
    pub rates_read: RefCell<Option<Task>>,
}

impl Session {
    pub fn new() -> Self {
        Self {
            root: RefCell::default(),
            settings_root: RefCell::default(),
            opening: Tasks::default(),
            ready: ReadyGate::new(READY_WITHIN, "NetworkManager isn't running"),
            waits: Waits::default(),
            scan_timer: Timer::default(),
            first_scan: Cell::default(),
            rates_timer: Timer::default(),
            rates_read: RefCell::default(),
        }
    }
}

impl Drop for Session {
    fn drop(&mut self) {
        self.ready.close("stopped following NetworkManager");
        self.waits.fail_all("stopped following NetworkManager");
    }
}
