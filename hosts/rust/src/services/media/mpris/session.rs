// What the MPRIS backend holds only while followed: dropping it disconnects, drops every proxy,
// abandons what is being made or read, and fails the requests waiting at its gate.
use std::cell::{Cell, RefCell};
use std::collections::BTreeMap;

use gtk::gio;

use super::player::Entry;
use crate::platform::dbus;
use crate::platform::guard::{Task, Tasks};
use crate::services::core::source::ReadyGate;

pub(super) struct Session {
    /// Open once the players present at the start are known and their proxies made.
    pub gate: ReadyGate,
    pub connection: RefCell<Option<gio::DBusConnection>>,
    pub subscription: RefCell<Option<gio::SignalSubscription>>,
    pub players: RefCell<BTreeMap<String, Entry>>,
    /// Players whose proxies are being made; a player gone or replaced abandons its task.
    pub arriving: RefCell<BTreeMap<String, Task>>,
    /// The names have been listed.
    pub listed: Cell<bool>,
    /// Connecting to the bus, and asking for the names.
    pub tasks: Tasks,
}

impl Session {
    pub fn new() -> Self {
        Self {
            gate: ReadyGate::new(dbus::TIMEOUT, "the media players aren't available"),
            connection: RefCell::default(),
            subscription: RefCell::default(),
            players: RefCell::default(),
            arriving: RefCell::default(),
            listed: Cell::default(),
            tasks: Tasks::default(),
        }
    }

    /// Opens the gate once the names are listed and no player is still arriving.
    pub fn settle(&self) {
        if self.listed.get() && self.arriving.borrow().is_empty() {
            self.gate.open();
        }
    }
}
