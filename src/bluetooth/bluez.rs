// The BlueZ backend: while followed, gio's ObjectManager client for `org.bluez`, which lists the
// adapters and devices as they come and go and caches their properties; each change rebuilds the
// snapshot from it. The client never starts BlueZ, and follows it when it starts or stops later.
// While discovery is held and the adapter is on, the backend keeps a discovery session of its own
// (BlueZ counts them per client); powering off ends it, so powering on starts it again. Stopping
// ends the session, drops the client and keeps the snapshot.
use std::cell::{Cell, RefCell};
use std::collections::{BTreeMap, BTreeSet};
use std::rc::{Rc, Weak};
use std::time::Duration;

use futures_channel::oneshot;
use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::convert::{self, ADAPTER, BATTERY, DEVICE, Object};
use super::{Backend, Follow, Outcome, Request, Snapshot, requests};
use crate::dbus;
use crate::guard::Handlers;
use crate::source::{Notifier, Source};

const NAME: &str = "org.bluez";
const CONNECT_WITHIN: Duration = Duration::from_secs(5);
/// The client's signals that change what it lists.
const CHANGES: [&str; 5] = [
    "object-added",
    "object-removed",
    "interface-added",
    "interface-removed",
    "interface-proxy-properties-changed",
];

pub struct Bluez {
    /// A test's private bus; the system bus if `None`.
    bus: Option<gio::DBusConnection>,
    /// Odd while followed; a reply for another generation no longer counts.
    generation: Cell<u64>,
    follow: Cell<Follow>,
    client: RefCell<Option<gio::DBusObjectManagerClient>>,
    handlers: RefCell<Option<Handlers<gio::DBusObjectManagerClient>>>,
    /// Requests made before the client was, waiting for it.
    waiting: RefCell<Vec<oneshot::Sender<()>>>,
    /// The adapter Lunebar's discovery session runs on.
    discovering_on: RefCell<Option<String>>,
    /// The addresses Lunebar is connecting, disconnecting or pairing, with how many calls each.
    busy: RefCell<BTreeMap<String, usize>>,
    snapshot: RefCell<Snapshot>,
    notifier: Notifier,
    weak: Weak<Bluez>,
}

impl Bluez {
    /// On the system bus.
    pub fn new() -> Rc<Self> {
        Self::on(None)
    }

    /// On `bus`, the system bus if `None`.
    pub fn on(bus: Option<gio::DBusConnection>) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            bus,
            generation: Cell::default(),
            follow: Cell::default(),
            client: RefCell::default(),
            handlers: RefCell::default(),
            waiting: RefCell::default(),
            discovering_on: RefCell::default(),
            busy: RefCell::default(),
            snapshot: RefCell::default(),
            notifier: Notifier::default(),
            weak: weak.clone(),
        })
    }

    fn following(&self) -> bool {
        self.generation.get() % 2 == 1
    }

    fn start(&self) {
        let generation = self.generation.get() + 1;
        self.generation.set(generation);
        let (weak, bus) = (self.weak.clone(), self.bus.clone());
        glib::spawn_future_local(async move {
            let made = glib::future_with_timeout(CONNECT_WITHIN, client(bus)).await;
            let Some(b) = weak.upgrade().filter(|b| b.generation.get() == generation) else {
                return;
            };
            match made {
                Ok(Ok(client)) => b.connected(client),
                Ok(Err(e)) => b.unreachable(&dbus::readable(&e)),
                Err(_) => b.unreachable("no answer from the bus"),
            }
        });
    }

    // No client: requests waiting fail now, and the fields read unavailable rather than pending.
    fn unreachable(&self, reason: &str) {
        log::warn!(target: "bluetooth", "can't follow BlueZ: {reason}");
        self.waiting.take();
        self.snapshot.replace(Snapshot::default());
        self.notifier.notify();
    }

    fn connected(&self, client: gio::DBusObjectManagerClient) {
        let weak = self.weak.clone();
        let refresh = Rc::new(move || {
            if let Some(b) = weak.upgrade() {
                b.refresh();
            }
        });
        let mut ids: Vec<_> = CHANGES
            .iter()
            .map(|signal| {
                let refresh = refresh.clone();
                client.connect_local(signal, false, move |_| {
                    refresh();
                    None
                })
            })
            .collect();
        ids.push(client.connect_notify_local(Some("name-owner"), move |_, _| refresh()));
        self.handlers.replace(Some(Handlers::new(&client, ids)));
        self.client.replace(Some(client));
        for waiting in self.waiting.take() {
            let _ = waiting.send(());
        }
        self.refresh();
    }

    fn stop(&self) {
        if let Some(path) = self.discovering_on.take() {
            self.call_adapter(&path, "StopDiscovery", |_| {});
        }
        self.generation.set(self.generation.get() + 1);
        self.handlers.replace(None);
        self.client.replace(None);
        self.waiting.take();
    }

    /// Resolves once the client is made; fails if it isn't within 5 s, or the backend stops.
    pub(super) fn ready(&self) -> impl Future<Output = Result<(), String>> + 'static {
        let (done, receiver) = oneshot::channel();
        if self.client.borrow().is_some() {
            let _ = done.send(());
        } else {
            self.waiting.borrow_mut().push(done);
        }
        async move {
            match glib::future_with_timeout(CONNECT_WITHIN, receiver).await {
                Ok(Ok(())) => Ok(()),
                _ => Err("BlueZ isn't reachable".to_owned()),
            }
        }
    }

    /// Each object's properties, for the interfaces read.
    pub(super) fn objects(&self) -> Vec<Object> {
        let Some(client) = self.client.borrow().clone() else { return Vec::new() };
        let props = |object: &gio::DBusObject, iface| {
            let iface = gio::prelude::DBusObjectExt::interface(object, iface)?;
            let proxy = iface.downcast::<gio::DBusProxy>().ok()?;
            Some(dbus::cached_all(&proxy))
        };
        client
            .objects()
            .iter()
            .map(|o| Object {
                path: o.object_path().into(),
                adapter: props(o, ADAPTER),
                device: props(o, DEVICE),
                battery: props(o, BATTERY),
            })
            .collect()
    }

    /// The proxy for `iface` at `path`.
    pub(super) fn proxy(&self, path: &str, iface: &str) -> Option<gio::DBusProxy> {
        let client = self.client.borrow().clone()?;
        let iface = gio::prelude::DBusObjectManagerExt::interface(&client, path, iface)?;
        iface.downcast::<gio::DBusProxy>().ok()
    }

    /// Marks `address` busy until the guard is dropped.
    pub(super) fn busy(self: &Rc<Self>, address: &str) -> Busy {
        *self.busy.borrow_mut().entry(address.to_owned()).or_default() += 1;
        self.refresh();
        Busy { bluez: self.weak.clone(), address: address.to_owned() }
    }

    // Stopped, or not connected yet, the snapshot stays as it was.
    fn refresh(&self) {
        if !self.following() || self.client.borrow().is_none() {
            return;
        }
        let objects = self.objects();
        let busy: BTreeSet<String> = self.busy.borrow().keys().cloned().collect();
        let snapshot = convert::snapshot(&objects, &busy);
        let adapter = convert::adapter(&objects).map(|a| a.path.clone());
        self.keep_discovery(adapter, snapshot.powered);
        // Published values are compared there, so an unchanged snapshot sends nothing.
        self.snapshot.replace(snapshot);
        self.notifier.notify();
    }

    // Keeps a session on the adapter while held and powered: started when wanted, on the new
    // adapter when it changes, ended when let go. A session on an adapter powered off or gone
    // ended with it in BlueZ.
    fn keep_discovery(&self, adapter: Option<String>, powered: bool) {
        let wanted = adapter.filter(|_| powered && self.follow.get().discovery);
        let running = self.discovering_on.replace(wanted.clone());
        if running == wanted {
            return;
        }
        if let Some(old) = running.filter(|_| powered) {
            self.call_adapter(&old, "StopDiscovery", |_| {});
        }
        if let Some(path) = wanted {
            // Failed, it is tried again on the next change.
            let weak = self.weak.clone();
            self.call_adapter(&path.clone(), "StartDiscovery", move |failed| {
                let Some(b) = weak.upgrade().filter(|_| failed) else { return };
                if b.discovering_on.borrow().as_deref() == Some(path.as_str()) {
                    b.discovering_on.replace(None);
                }
            });
        }
    }

    // Calls `method` on the adapter at `path`; `then(failed)` after.
    fn call_adapter(&self, path: &str, method: &'static str, then: impl FnOnce(bool) + 'static) {
        let Some(proxy) = self.proxy(path, ADAPTER) else { return then(true) };
        glib::spawn_future_local(async move {
            let flags = gio::DBusCallFlags::NO_AUTO_START;
            let result = proxy.call_future(method, None, flags, dbus::TIMEOUT_MS).await;
            if let Err(e) = &result {
                log::warn!(target: "bluetooth", "{method}: {}", dbus::readable(e));
            }
            then(result.is_err());
        });
    }
}

/// An address marked busy; dropping it clears the mark.
pub(super) struct Busy {
    bluez: Weak<Bluez>,
    address: String,
}

impl Drop for Busy {
    fn drop(&mut self) {
        let Some(b) = self.bluez.upgrade() else { return };
        {
            let mut busy = b.busy.borrow_mut();
            let count = busy.get_mut(&self.address).map(|c| {
                *c -= 1;
                *c
            });
            if count == Some(0) {
                busy.remove(&self.address);
            }
        }
        b.refresh();
    }
}

async fn client(
    bus: Option<gio::DBusConnection>,
) -> Result<gio::DBusObjectManagerClient, glib::Error> {
    let connection = match bus {
        Some(bus) => bus,
        None => gio::bus_get_future(gio::BusType::System).await?,
    };
    let flags = gio::DBusObjectManagerClientFlags::DO_NOT_AUTO_START;
    gio::DBusObjectManagerClient::new_future_with_fn(
        &connection,
        flags,
        NAME,
        "/",
        dbus::proxy_type,
    )
    .await
}

impl Source for Bluez {
    type Snapshot = Snapshot;
    type Follow = Follow;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.notifier.listen(on_change);
    }

    fn follow(&self, follow: Follow) {
        let was = self.follow.replace(follow);
        match (follow.any(), self.following()) {
            (true, false) => self.start(),
            (false, true) => self.stop(),
            _ => {}
        }
        // From idle: `follow` runs inside a reader's lease, and a snapshot published there would
        // land in the middle of that reader's computation.
        if follow != was {
            let weak = self.weak.clone();
            glib::idle_add_local_once(move || {
                if let Some(b) = weak.upgrade() {
                    b.refresh();
                }
            });
        }
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.borrow().clone()
    }
}

impl Backend for Bluez {
    fn send(&self, request: Request) -> Outcome {
        requests::send(self.weak.clone(), request)
    }
}

#[cfg(test)]
#[path = "bluez_tests.rs"]
mod tests;
