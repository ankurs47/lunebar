// An ObjectManager's tree for `bar.dbus`'s `bus.objects` (api.md, "D-Bus"), in JSON: gio's client
// follows objects coming and going and their properties; each change sends the whole tree, once
// per main-loop turn however many arrived together.
use std::cell::Cell;
use std::rc::Rc;
use std::time::Duration;

use gtk::gio::prelude::*;
use gtk::{gio, glib};
use serde_json::{Map, Value as Json};

use super::dbus_proxy::properties;
use crate::engine::HostError;

const OPEN_TIMEOUT: Duration = Duration::from_secs(10);
/// The client's signals that change the tree.
const CHANGES: [&str; 5] = [
    "object-added",
    "object-removed",
    "interface-added",
    "interface-removed",
    "interface-proxy-properties-changed",
];

/// An open client. Dropping it stops its callbacks.
pub struct Objects {
    client: gio::DBusObjectManagerClient,
    handlers: Vec<glib::SignalHandlerId>,
    /// Cleared when dropped, for a tree already queued.
    alive: Rc<Cell<bool>>,
}

impl Objects {
    /// Opens the manager at `path` of `name`, then calls `on_tree` with the tree after changes.
    pub async fn open(
        connection: gio::DBusConnection,
        name: String,
        path: String,
        on_tree: impl Fn(Json) + 'static,
    ) -> Result<Self, HostError> {
        let flags = gio::DBusObjectManagerClientFlags::DO_NOT_AUTO_START;
        // With a type function, as gio-rs 0.22 leaks a box when given none (no destroy notify).
        let making = gio::DBusObjectManagerClient::new_future_with_fn(
            &connection,
            flags,
            &name,
            &path,
            proxy_type,
        );
        let client = glib::future_with_timeout(OPEN_TIMEOUT, making)
            .await
            .map_err(|_| HostError::failed(format!("no answer from {name}")))??;
        let alive = Rc::new(Cell::new(true));
        let handlers = watch(&client, &alive, on_tree);
        Ok(Self { client, handlers, alive })
    }

    /// `{ [path]: { [iface]: { [property]: value } } }`, paths sorted; empty while the name has no
    /// owner.
    pub fn tree(&self) -> Json {
        tree(&self.client)
    }

    #[cfg(test)]
    pub fn client(&self) -> &gio::DBusObjectManagerClient {
        &self.client
    }
}

impl Drop for Objects {
    fn drop(&mut self) {
        self.alive.set(false);
        for handler in self.handlers.drain(..) {
            self.client.disconnect(handler);
        }
    }
}

fn watch(
    client: &gio::DBusObjectManagerClient,
    alive: &Rc<Cell<bool>>,
    on_tree: impl Fn(Json) + 'static,
) -> Vec<glib::SignalHandlerId> {
    let changed = Rc::new(coalesced(client, alive.clone(), on_tree));
    let mut handlers: Vec<_> = CHANGES
        .iter()
        .map(|signal| {
            let changed = changed.clone();
            client.connect_local(signal, false, move |_| {
                changed();
                None
            })
        })
        .collect();
    handlers.push(client.connect_notify_local(Some("name-owner"), move |_, _| changed()));
    handlers
}

/// A change: `on_tree` with the tree on the next idle, once for all the changes before it; not
/// once the `Objects` is dropped, though gio may still hold the client then.
fn coalesced(
    client: &gio::DBusObjectManagerClient,
    alive: Rc<Cell<bool>>,
    on_tree: impl Fn(Json) + 'static,
) -> impl Fn() + 'static {
    let (weak, pending, on_tree) =
        (client.downgrade(), Rc::new(Cell::new(false)), Rc::new(on_tree));
    move || {
        if pending.replace(true) {
            return;
        }
        let (weak, pending, alive, on_tree) =
            (weak.clone(), pending.clone(), alive.clone(), on_tree.clone());
        glib::idle_add_local_once(move || {
            pending.set(false);
            if let Some(client) = weak.upgrade().filter(|_| alive.get()) {
                on_tree(tree(&client));
            }
        });
    }
}

/// The types GLib uses when given no function: an object proxy, and a plain proxy per interface.
fn proxy_type(_: &gio::DBusObjectManagerClient, _: &str, iface: Option<&str>) -> glib::Type {
    match iface {
        Some(_) => gio::DBusProxy::static_type(),
        None => gio::DBusObjectProxy::static_type(),
    }
}

fn tree(client: &gio::DBusObjectManagerClient) -> Json {
    let mut objects = client.objects();
    objects.sort_by_key(|object| object.object_path());
    let mut tree = Map::new();
    for object in objects {
        let mut interfaces = Map::new();
        for interface in object.interfaces() {
            if let Ok(proxy) = interface.downcast::<gio::DBusProxy>() {
                interfaces.insert(proxy.interface_name().into(), properties(&proxy));
            }
        }
        tree.insert(object.object_path().into(), Json::Object(interfaces));
    }
    Json::Object(tree)
}
