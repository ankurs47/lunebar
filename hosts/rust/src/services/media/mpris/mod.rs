// The MPRIS backend: while followed, a connection to the session bus, a watch on names under
// `org.mpris.MediaPlayer2`, and two proxies per player (its root and its player interface) on
// gio's cached properties. Each change rebuilds the snapshot. While positions are followed, a
// player's is read when it starts, seeks, changes status, track or rate; the service counts on
// from there. Stopping drops every proxy and abandons what is being made or read, and keeps the
// snapshot.
mod player;
mod requests;
mod session;

#[cfg(test)]
mod tests;

use std::cell::{Cell, RefCell};
use std::future::Future;
use std::rc::{Rc, Weak};

use gtk::{gio, glib};

use super::{Backend, Current, Follow, Request, Snapshot, convert};
use crate::platform::dbus::{self, Bus, Object};
use crate::platform::guard::Task;
use crate::services::core::source::{Notifier, Source, Write};
use player::Entry;
use session::Session;

const PREFIX: &str = "org.mpris.MediaPlayer2.";
const BUS_DAEMON: Object<'static> = Object {
    name: "org.freedesktop.DBus",
    path: "/org/freedesktop/DBus",
    iface: "org.freedesktop.DBus",
};

pub struct Mpris {
    bus: Bus,
    follow: Cell<Follow>,
    active: RefCell<Option<Session>>,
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
            follow: Cell::default(),
            active: RefCell::default(),
            current: RefCell::default(),
            snapshot: RefCell::default(),
            notifier: Notifier::default(),
            weak: weak.clone(),
        })
    }

    fn following(&self) -> bool {
        self.active.borrow().is_some()
    }

    /// Runs `f` on the session, if followed.
    fn session<R>(&self, f: impl FnOnce(&Session) -> R) -> Option<R> {
        self.active.borrow().as_ref().map(f)
    }

    /// Runs `f` on the player `name`, if it is here.
    fn with_entry<R>(&self, name: &str, f: impl FnOnce(&mut Entry) -> R) -> Option<R> {
        self.session(|s| s.players.borrow_mut().get_mut(name).map(f)).flatten()
    }

    /// Runs the future `make` builds for as long as the session lasts.
    fn in_session<F: Future<Output = ()> + 'static>(
        &self,
        make: impl FnOnce(gio::Cancellable) -> F + 'static,
    ) {
        self.session(|s| s.tasks.spawn(make));
    }

    fn start(&self) {
        self.active.replace(Some(Session::new()));
        let (bus, weak) = (self.bus.clone(), self.weak.clone());
        self.in_session(|cancel| async move {
            let connected = bus.connect_until(&cancel).await;
            let Some(m) = weak.upgrade() else { return };
            match connected {
                Ok(connection) => m.connected(connection),
                Err(e) => {
                    log::warn!(target: "media", "can't reach the session bus: {e}");
                    m.session(|s| s.gate.fail("can't reach the session bus"));
                    // Publishes `available: false`, so the fields aren't pending for good.
                    m.refresh();
                }
            }
        });
    }

    fn stop(&self) {
        // Dropping the session ends its tasks and fails the requests waiting at its gate.
        self.active.take();
    }

    fn connected(&self, connection: gio::DBusConnection) {
        let subscription = self.subscribe(&connection);
        self.session(|s| {
            s.subscription.replace(Some(subscription));
            s.connection.replace(Some(connection.clone()));
        });
        self.list_names(connection);
        self.refresh();
    }

    fn subscribe(&self, connection: &gio::DBusConnection) -> gio::SignalSubscription {
        let weak = self.weak.clone();
        connection.subscribe_to_signal(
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
        )
    }

    fn list_names(&self, connection: gio::DBusConnection) {
        let weak = self.weak.clone();
        self.in_session(|_| async move {
            let reply = dbus::call(&connection, BUS_DAEMON, "ListNames", None).await;
            let Some(m) = weak.upgrade() else { return };
            let names = reply.ok().and_then(|v| v.get::<(Vec<String>,)>());
            for name in names.map(|(names,)| names).unwrap_or_default() {
                m.owner_changed(&name, false, true);
            }
            m.session(|s| {
                s.listed.set(true);
                s.settle();
            });
        });
    }

    // A name appeared, went, or changed hands.
    fn owner_changed(&self, name: &str, had_owner: bool, has_owner: bool) {
        if !is_player(name) {
            return;
        }
        if had_owner {
            self.session(|s| {
                s.players.borrow_mut().remove(name);
                s.arriving.borrow_mut().remove(name);
            });
            // The last one still arriving may have been the one the gate waited for.
            self.session(Session::settle);
        }
        if has_owner {
            self.add_player(name);
        }
        self.refresh();
    }

    fn add_player(&self, name: &str) {
        let connection = self.session(|s| s.connection.borrow().clone()).flatten();
        let Some(connection) = connection else { return };
        // Already here, or on its way: `ListNames` and `NameOwnerChanged` may both say so.
        let known = self.session(|s| {
            s.players.borrow().contains_key(name) || s.arriving.borrow().contains_key(name)
        });
        if known != Some(false) {
            return;
        }
        let weak = self.weak.clone();
        let task = Task::spawn({
            let name = name.to_owned();
            |cancel| async move {
                let entry = Entry::connect(&connection, &name, &weak, &cancel).await;
                let Some(m) = weak.upgrade() else { return };
                m.arrived(&name, entry);
            }
        });
        self.session(|s| s.arriving.borrow_mut().insert(name.to_owned(), task));
    }

    // The proxies for `name` are made, or it went before they were.
    fn arrived(&self, name: &str, entry: Option<Entry>) {
        self.session(|s| {
            // Done: let go of the task, which is the caller.
            let task = s.arriving.borrow_mut().remove(name);
            task.into_iter().for_each(Task::detach);
            if let Some(entry) = entry {
                s.players.borrow_mut().insert(name.to_owned(), entry);
            }
        });
        self.sync_position(name);
        self.session(Session::settle);
        self.refresh();
    }

    /// Reads the player's position now, while positions are followed.
    fn sync_position(&self, name: &str) {
        if !self.follow.get().position {
            return;
        }
        let Some(proxy) = self.with_entry(name, |e| e.player_proxy()) else { return };
        let (weak, id) = (self.weak.clone(), name.to_owned());
        let task = glib::spawn_future_local(async move {
            let position = player::read_position(&proxy).await;
            let Some(m) = weak.upgrade() else { return };
            // Positions may have stopped being followed while the read was out.
            if !m.follow.get().position {
                return;
            }
            m.with_entry(&id, |entry| entry.set_position(position));
            m.refresh();
        });
        self.with_entry(name, |entry| entry.reading(task));
    }

    fn follow_position(&self, on: bool) {
        let names: Vec<String> =
            self.session(|s| s.players.borrow().keys().cloned().collect()).unwrap_or_default();
        if !on {
            self.session(|s| s.players.borrow_mut().values_mut().for_each(|e| e.position = None));
            self.refresh();
        }
        names.iter().filter(|_| on).for_each(|name| self.sync_position(name));
    }

    // Stopped, the snapshot stays as it was.
    fn refresh(&self) {
        let Some((mut players, available)) = self.session(|s| {
            let players: Vec<_> = s.players.borrow().values().map(Entry::player).collect();
            (players, s.connection.borrow().is_some())
        }) else {
            return;
        };
        players.sort_by(|a, b| (&a.name, &a.id).cmp(&(&b.name, &b.id)));
        let current = self.current.borrow_mut().pick(&players);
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
    fn send(&self, request: Request) -> Write {
        let ready = self.session(|s| s.gate.wait());
        Box::pin(requests::send(ready, self.weak.clone(), request))
    }
}
