// The MPRIS backend: while followed, a connection to the session bus, a watch on names under
// `org.mpris.MediaPlayer2`, and two proxies per player (its root and its player interface) on
// gio's cached properties. Each change rebuilds the snapshot. While positions are followed, a
// player's is read when it starts, seeks, changes status, track or rate; the service counts on
// from there. Stopping drops every proxy and abandons what is being made or read, and keeps the
// snapshot.
mod player;
mod requests;

#[cfg(test)]
mod tests;

use std::cell::{Cell, RefCell};
use std::collections::BTreeMap;
use std::rc::{Rc, Weak};

use gtk::{gio, glib};

use super::{Backend, Current, Follow, Request, Snapshot, convert};
use crate::dbus::{self, Bus, Object};
use crate::guard::Task;
use crate::source::{Notifier, Source};
use player::Entry;

const PREFIX: &str = "org.mpris.MediaPlayer2.";
const BUS_DAEMON: Object<'static> = Object {
    name: "org.freedesktop.DBus",
    path: "/org/freedesktop/DBus",
    iface: "org.freedesktop.DBus",
};

pub struct Mpris {
    bus: Bus,
    running: Cell<bool>,
    follow: Cell<Follow>,
    connection: RefCell<Option<gio::DBusConnection>>,
    subscription: RefCell<Option<gio::SignalSubscription>>,
    players: RefCell<BTreeMap<String, Entry>>,
    /// Connecting to the bus; stopping abandons it.
    connecting: RefCell<Option<Task>>,
    /// Asking for the names; stopping abandons it.
    listing: RefCell<Option<glib::JoinHandle<()>>>,
    /// Players whose proxies are being made; a player gone or replaced abandons its task.
    arriving: RefCell<BTreeMap<String, Task>>,
    current: RefCell<Current>,
    snapshot: RefCell<Snapshot>,
    notifier: Notifier,
    weak: Weak<Mpris>,
}

impl Mpris {
    /// On `bus`: the session bus, or in tests the connection they made.
    pub fn new(bus: Bus) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            bus,
            running: Cell::default(),
            follow: Cell::default(),
            connection: RefCell::default(),
            subscription: RefCell::default(),
            players: RefCell::default(),
            connecting: RefCell::default(),
            listing: RefCell::default(),
            arriving: RefCell::default(),
            current: RefCell::default(),
            snapshot: RefCell::default(),
            notifier: Notifier::default(),
            weak: weak.clone(),
        })
    }

    fn following(&self) -> bool {
        self.running.get()
    }

    fn start(&self) {
        self.running.set(true);
        let (bus, weak) = (self.bus.clone(), self.weak.clone());
        let task = Task::spawn(|cancel| async move {
            let connected = bus.connect_until(&cancel).await;
            let Some(m) = weak.upgrade() else { return };
            match connected {
                Ok(connection) => m.connected(connection),
                Err(e) => {
                    log::warn!(target: "media", "can't reach the session bus: {e}");
                    // Publishes `available: false`, so the fields aren't pending for good.
                    m.refresh();
                }
            }
        });
        self.connecting.replace(Some(task));
    }

    fn stop(&self) {
        self.running.set(false);
        self.connecting.take();
        self.listing.take().iter().for_each(|task| task.abort());
        self.connection.take();
        self.subscription.take();
        self.players.borrow_mut().clear();
        self.arriving.take();
    }

    fn connected(&self, connection: gio::DBusConnection) {
        self.subscribe(&connection);
        self.connection.replace(Some(connection.clone()));
        self.list_names(connection);
        self.refresh();
    }

    fn subscribe(&self, connection: &gio::DBusConnection) {
        let weak = self.weak.clone();
        let id = connection.subscribe_to_signal(
            Some(BUS_DAEMON.name),
            Some(BUS_DAEMON.iface),
            Some("NameOwnerChanged"),
            Some(BUS_DAEMON.path),
            Some("org.mpris.MediaPlayer2"),
            gio::DBusSignalFlags::MATCH_ARG0_NAMESPACE,
            move |signal| {
                let Some((name, old, new)) = signal.parameters.get::<(String, String, String)>()
                else {
                    return;
                };
                if let Some(m) = weak.upgrade() {
                    m.owner_changed(&name, !old.is_empty(), !new.is_empty());
                }
            },
        );
        self.subscription.replace(Some(id));
    }

    fn list_names(&self, connection: gio::DBusConnection) {
        let weak = self.weak.clone();
        let task = glib::spawn_future_local(async move {
            let reply = dbus::call(&connection, BUS_DAEMON, "ListNames", None).await;
            let Some(m) = weak.upgrade() else { return };
            let names = reply.ok().and_then(|v| v.get::<(Vec<String>,)>());
            for name in names.map(|(names,)| names).unwrap_or_default() {
                m.owner_changed(&name, false, true);
            }
        });
        self.listing.replace(Some(task));
    }

    // A name appeared, went, or changed hands.
    fn owner_changed(&self, name: &str, had_owner: bool, has_owner: bool) {
        if !is_player(name) {
            return;
        }
        if had_owner {
            self.players.borrow_mut().remove(name);
            self.arriving.borrow_mut().remove(name);
        }
        if has_owner {
            self.add_player(name);
        }
        self.refresh();
    }

    fn add_player(&self, name: &str) {
        let Some(connection) = self.connection.borrow().clone() else { return };
        // Already here, or on its way: `ListNames` and `NameOwnerChanged` may both say so.
        if self.players.borrow().contains_key(name) || self.arriving.borrow().contains_key(name) {
            return;
        }
        let weak = self.weak.clone();
        let name = name.to_owned();
        let task = Task::spawn({
            let name = name.clone();
            |cancel| async move {
                let entry = Entry::connect(&connection, &name, &weak, &cancel).await;
                let Some(m) = weak.upgrade() else { return };
                // Done: let go of the task, which is this one.
                let arrived = m.arriving.borrow_mut().remove(&name);
                arrived.into_iter().for_each(Task::detach);
                let Some(entry) = entry else { return };
                m.players.borrow_mut().insert(name.clone(), entry);
                m.sync_position(&name);
                m.refresh();
            }
        });
        self.arriving.borrow_mut().insert(name, task);
    }

    /// Reads the player's position now, while positions are followed.
    fn sync_position(&self, name: &str) {
        if !self.follow.get().position {
            return;
        }
        let Some(proxy) = self.players.borrow().get(name).map(Entry::player_proxy) else { return };
        let (weak, id) = (self.weak.clone(), name.to_owned());
        let task = glib::spawn_future_local(async move {
            let position = player::read_position(&proxy).await;
            let Some(m) = weak.upgrade() else { return };
            // Positions may have stopped being followed while the read was out.
            if !m.follow.get().position {
                return;
            }
            if let Some(entry) = m.players.borrow_mut().get_mut(&id) {
                entry.set_position(position);
            }
            m.refresh();
        });
        if let Some(entry) = self.players.borrow_mut().get_mut(name) {
            entry.reading(task);
        }
    }

    fn follow_position(&self, on: bool) {
        let names: Vec<String> = self.players.borrow().keys().cloned().collect();
        if !on {
            self.players.borrow_mut().values_mut().for_each(|e| e.position = None);
            self.refresh();
        }
        names.iter().filter(|_| on).for_each(|name| self.sync_position(name));
    }

    // Stopped, the snapshot stays as it was.
    fn refresh(&self) {
        if !self.following() {
            return;
        }
        let mut players: Vec<_> = self.players.borrow().values().map(Entry::player).collect();
        players.sort_by(|a, b| (&a.name, &a.id).cmp(&(&b.name, &b.id)));
        let current = self.current.borrow_mut().pick(&players);
        let available = self.connection.borrow().is_some();
        self.snapshot.replace(Snapshot { available, players, current });
        // Published values are compared there, so an unchanged snapshot sends nothing.
        self.notifier.notify();
    }
}

// Players are named under the MPRIS prefix; playerctld mirrors another player, which would list
// twice.
fn is_player(name: &str) -> bool {
    name.starts_with(PREFIX) && convert::short_name(name) != "playerctld"
}

impl Source for Mpris {
    type Snapshot = Snapshot;
    type Follow = Follow;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.notifier.listen(on_change);
    }

    fn follow(&self, follow: Follow) {
        let before = self.follow.replace(follow);
        // Positions belong to players, so following either needs the connection.
        match (follow.players || follow.position, self.following()) {
            (true, false) => self.start(),
            (false, true) => self.stop(),
            _ => {}
        }
        if self.following() && before.position != follow.position {
            self.follow_position(follow.position);
        }
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.borrow().clone()
    }
}

impl Backend for Mpris {
    fn send(&self, request: Request, done: Box<dyn FnOnce(bool)>) {
        requests::send(self, request, done);
    }
}
