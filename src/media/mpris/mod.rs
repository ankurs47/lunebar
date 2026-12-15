// The MPRIS backend: while followed, a connection to the session bus, a watch on names under
// `org.mpris.MediaPlayer2`, and two proxies per player (its root and its player interface) on
// gio's cached properties. Each change rebuilds the snapshot. While positions are followed, a
// player's is read when it starts, seeks, changes status, track or rate; the service counts on
// from there. Stopping drops every proxy and keeps the snapshot. Replies for an older start are
// ignored.
mod player;
mod requests;

#[cfg(test)]
mod tests;

use std::cell::{Cell, RefCell};
use std::collections::BTreeMap;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::{gio, glib};

use super::{Backend, Current, Follow, Request, Snapshot, convert};
use crate::source::{Notifier, Source};
use player::Entry;

const PREFIX: &str = "org.mpris.MediaPlayer2.";
const CONNECT_TIMEOUT: Duration = Duration::from_secs(5);

/// Where the bus comes from: the session bus, or a connection a test made.
enum Bus {
    Session,
    Given(gio::DBusConnection),
}

pub struct Mpris {
    bus: Bus,
    generation: Cell<u64>,
    follow: Cell<Follow>,
    connection: RefCell<Option<gio::DBusConnection>>,
    subscription: RefCell<Option<gio::SignalSubscription>>,
    players: RefCell<BTreeMap<String, Entry>>,
    /// Players whose proxies are being made.
    arriving: RefCell<BTreeMap<String, u64>>,
    /// Numbers each arrival, so a stale one's proxies are dropped.
    tickets: Cell<u64>,
    current: RefCell<Current>,
    snapshot: RefCell<Snapshot>,
    notifier: Notifier,
    weak: Weak<Mpris>,
}

impl Mpris {
    pub fn new() -> Rc<Self> {
        Self::on(Bus::Session)
    }

    /// For tests: on `connection` rather than the session bus.
    pub fn on_connection(connection: gio::DBusConnection) -> Rc<Self> {
        Self::on(Bus::Given(connection))
    }

    fn on(bus: Bus) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            bus,
            generation: Cell::default(),
            follow: Cell::default(),
            connection: RefCell::default(),
            subscription: RefCell::default(),
            players: RefCell::default(),
            arriving: RefCell::default(),
            tickets: Cell::default(),
            current: RefCell::default(),
            snapshot: RefCell::default(),
            notifier: Notifier::default(),
            weak: weak.clone(),
        })
    }

    // Generations are odd while followed; a reply for another generation no longer counts.
    fn following(&self) -> bool {
        self.generation.get() % 2 == 1
    }

    // This start's backend, if it's still the current one.
    fn current_start(weak: &Weak<Self>, generation: u64) -> Option<Rc<Self>> {
        weak.upgrade().filter(|m| m.generation.get() == generation)
    }

    fn start(&self) {
        let generation = self.generation.get() + 1;
        self.generation.set(generation);
        let weak = self.weak.clone();
        let given = match &self.bus {
            Bus::Session => None,
            Bus::Given(connection) => Some(connection.clone()),
        };
        glib::spawn_future_local(async move {
            let connected = connect(given).await;
            let Some(m) = Self::current_start(&weak, generation) else { return };
            match connected {
                Ok(connection) => m.connected(connection, generation),
                Err(e) => {
                    log::warn!(target: "media", "can't reach the session bus: {e}");
                    // Publishes `available: false`, so the fields aren't pending for good.
                    m.refresh();
                }
            }
        });
    }

    fn stop(&self) {
        self.generation.set(self.generation.get() + 1);
        self.connection.take();
        self.subscription.take();
        self.players.borrow_mut().clear();
        self.arriving.borrow_mut().clear();
    }

    fn connected(&self, connection: gio::DBusConnection, generation: u64) {
        self.subscribe(&connection, generation);
        self.connection.replace(Some(connection.clone()));
        self.snapshot.borrow_mut().available = true;
        self.list_names(&connection, generation);
        self.refresh();
    }

    fn subscribe(&self, connection: &gio::DBusConnection, generation: u64) {
        let weak = self.weak.clone();
        let id = connection.subscribe_to_signal(
            Some("org.freedesktop.DBus"),
            Some("org.freedesktop.DBus"),
            Some("NameOwnerChanged"),
            Some("/org/freedesktop/DBus"),
            Some("org.mpris.MediaPlayer2"),
            gio::DBusSignalFlags::MATCH_ARG0_NAMESPACE,
            move |signal| {
                let Some((name, old, new)) = signal.parameters.get::<(String, String, String)>()
                else {
                    return;
                };
                if let Some(m) = Self::current_start(&weak, generation) {
                    m.owner_changed(&name, !old.is_empty(), !new.is_empty(), generation);
                }
            },
        );
        self.subscription.replace(Some(id));
    }

    fn list_names(&self, connection: &gio::DBusConnection, generation: u64) {
        let weak = self.weak.clone();
        connection.call(
            Some("org.freedesktop.DBus"),
            "/org/freedesktop/DBus",
            "org.freedesktop.DBus",
            "ListNames",
            None,
            None,
            gio::DBusCallFlags::NONE,
            crate::dbus::TIMEOUT_MS,
            gio::Cancellable::NONE,
            move |result| {
                let Some(m) = Self::current_start(&weak, generation) else { return };
                let names = result.ok().and_then(|v| v.get::<(Vec<String>,)>());
                for name in names.map(|(names,)| names).unwrap_or_default() {
                    m.owner_changed(&name, false, true, generation);
                }
            },
        );
    }

    // A name appeared, went, or changed hands.
    fn owner_changed(&self, name: &str, had_owner: bool, has_owner: bool, generation: u64) {
        if !is_player(name) {
            return;
        }
        if had_owner {
            self.players.borrow_mut().remove(name);
            self.arriving.borrow_mut().remove(name);
        }
        if has_owner {
            self.add_player(name, generation);
        }
        self.refresh();
    }

    fn add_player(&self, name: &str, generation: u64) {
        let Some(connection) = self.connection.borrow().clone() else { return };
        // Already here, or on its way: `ListNames` and `NameOwnerChanged` may both say so.
        if self.players.borrow().contains_key(name) || self.arriving.borrow().contains_key(name) {
            return;
        }
        let ticket = self.tickets.get() + 1;
        self.tickets.set(ticket);
        self.arriving.borrow_mut().insert(name.to_owned(), ticket);
        let weak = self.weak.clone();
        let name = name.to_owned();
        glib::spawn_future_local(async move {
            let entry = Entry::connect(&connection, &name).await;
            let Some(m) = Self::current_start(&weak, generation) else { return };
            // Gone, or replaced by another owner's, while its proxies were made: only the
            // latest ticket counts.
            if m.arriving.borrow().get(&name) != Some(&ticket) {
                return;
            }
            m.arriving.borrow_mut().remove(&name);
            let Some(entry) = entry else { return };
            entry.watch(&m.weak, &name, generation);
            m.players.borrow_mut().insert(name.clone(), entry);
            m.sync_position(&name);
            m.refresh();
        });
    }

    /// Reads the player's position now, while positions are followed.
    fn sync_position(&self, name: &str) {
        if !self.follow.get().position {
            return;
        }
        let Some(entry) = self.players.borrow().get(name).map(Entry::player_proxy) else { return };
        let (weak, name, generation) = (self.weak.clone(), name.to_owned(), self.generation.get());
        glib::spawn_future_local(async move {
            let position = player::read_position(&entry).await;
            let Some(m) = Self::current_start(&weak, generation) else { return };
            // Positions may have stopped being followed while the read was out.
            if !m.follow.get().position {
                return;
            }
            if let Some(entry) = m.players.borrow_mut().get_mut(&name) {
                entry.set_position(position);
            }
            m.refresh();
        });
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

async fn connect(given: Option<gio::DBusConnection>) -> Result<gio::DBusConnection, String> {
    if let Some(connection) = given {
        return Ok(connection);
    }
    match glib::future_with_timeout(CONNECT_TIMEOUT, gio::bus_get_future(gio::BusType::Session))
        .await
    {
        Ok(connected) => connected.map_err(|e| e.to_string()),
        Err(_) => Err("no answer".into()),
    }
}

impl Source for Mpris {
    type Snapshot = Snapshot;
    type Follow = Follow;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.notifier.listen(on_change);
    }

    fn follow(&self, follow: Follow) {
        let before = self.follow.replace(follow);
        match (follow.players, self.following()) {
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
