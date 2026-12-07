// The StatusNotifierWatcher, run when nobody else runs one (services.md, `svc.tray`): apps register
// their items with it and hosts read them from it. It asks for the name and waits in line while
// another watcher has it, so it takes over when that one goes; apps watch the name and register
// again with whoever owns it. An item goes when its bus name loses its owner.
use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::registry::{self, Registry};

pub const NAME: &str = "org.kde.StatusNotifierWatcher";
pub const PATH: &str = "/StatusNotifierWatcher";

const XML: &str = r#"<node>
  <interface name="org.kde.StatusNotifierWatcher">
    <method name="RegisterStatusNotifierItem"><arg name="service" type="s" direction="in"/></method>
    <method name="RegisterStatusNotifierHost"><arg name="service" type="s" direction="in"/></method>
    <property name="RegisteredStatusNotifierItems" type="as" access="read"/>
    <property name="IsStatusNotifierHostRegistered" type="b" access="read"/>
    <property name="ProtocolVersion" type="i" access="read"/>
    <signal name="StatusNotifierItemRegistered"><arg type="s"/></signal>
    <signal name="StatusNotifierItemUnregistered"><arg type="s"/></signal>
    <signal name="StatusNotifierHostRegistered"/>
    <signal name="StatusNotifierHostUnregistered"/>
  </interface>
</node>"#;

pub struct Watcher {
    connection: gio::DBusConnection,
    registry: RefCell<Registry>,
    /// Host bus names.
    hosts: RefCell<Vec<String>>,
    /// A watch per bus name an item or host lives on.
    watches: RefCell<HashMap<String, gio::WatcherId>>,
    owner: RefCell<Option<gio::OwnerId>>,
    object: RefCell<Option<gio::RegistrationId>>,
    weak: Weak<Watcher>,
}

impl Watcher {
    /// Exports the watcher on `connection` and asks for its name.
    pub fn start(connection: &gio::DBusConnection) -> Rc<Self> {
        let watcher = Rc::new_cyclic(|weak| Self {
            connection: connection.clone(),
            registry: RefCell::default(),
            hosts: RefCell::default(),
            watches: RefCell::default(),
            owner: RefCell::default(),
            object: RefCell::default(),
            weak: weak.clone(),
        });
        match watcher.export() {
            Ok(id) => {
                watcher.object.replace(Some(id));
                watcher.own_name();
            }
            Err(e) => log::warn!(target: "tray", "can't export the watcher: {e}"),
        }
        watcher
    }

    fn export(&self) -> Result<gio::RegistrationId, glib::Error> {
        let info = gio::DBusNodeInfo::for_xml(XML)?;
        let iface = info
            .lookup_interface(NAME)
            .ok_or_else(|| glib::Error::new(gio::IOErrorEnum::Failed, "no watcher interface"))?;
        let (calls, reads) = (self.weak.clone(), self.weak.clone());
        self.connection
            .register_object(PATH, &iface)
            .method_call(move |_, sender, _, _, method, args, invocation| match calls.upgrade() {
                Some(w) => w.called(sender.unwrap_or_default(), method, &args, invocation),
                None => invocation.return_dbus_error("org.freedesktop.DBus.Error.Failed", "gone"),
            })
            .property(move |_, _, _, _, name| {
                reads.upgrade().map_or_else(|| false.to_variant(), |w| w.property(name))
            })
            .build()
    }

    fn own_name(&self) {
        let (acquired, lost) = (self.weak.clone(), self.weak.clone());
        let id = gio::bus_own_name_on_connection(
            &self.connection,
            NAME,
            gio::BusNameOwnerFlags::NONE,
            move |_, _| {
                if acquired.upgrade().is_some() {
                    log::debug!(target: "tray", "running the StatusNotifierWatcher");
                }
            },
            // Lost, or never had: another watcher runs. Its registrations are its own.
            move |_, _| {
                if let Some(w) = lost.upgrade() {
                    w.forget_all();
                }
            },
        );
        self.owner.replace(Some(id));
    }

    fn called(
        &self,
        sender: &str,
        method: &str,
        args: &glib::Variant,
        call: gio::DBusMethodInvocation,
    ) {
        let arg = args.get::<(String,)>().map(|(s,)| s).unwrap_or_default();
        match method {
            "RegisterStatusNotifierItem" => self.register_item(sender, &arg),
            "RegisterStatusNotifierHost" => self.register_host(sender),
            _ => {}
        }
        call.return_value(None);
    }

    fn property(&self, name: &str) -> glib::Variant {
        match name {
            "RegisteredStatusNotifierItems" => self.registry.borrow().ids().to_variant(),
            "IsStatusNotifierHostRegistered" => (!self.hosts.borrow().is_empty()).to_variant(),
            _ => 0i32.to_variant(),
        }
    }

    fn register_item(&self, sender: &str, arg: &str) {
        let Some((name, path)) = registry::parse(sender, arg) else {
            log::debug!(target: "tray", "ignored the registration '{arg}' from {sender}");
            return;
        };
        let id = registry::id(&name, &path);
        if self.registry.borrow_mut().add(id.clone(), name.clone()) {
            self.watch(&name);
        }
        // Announced again when registered again: hosts read the item afresh.
        self.emit("StatusNotifierItemRegistered", Some((id,).to_variant()));
    }

    fn register_host(&self, sender: &str) {
        if self.hosts.borrow().iter().any(|h| h == sender) {
            return;
        }
        self.hosts.borrow_mut().push(sender.to_owned());
        self.watch(sender);
        self.emit("StatusNotifierHostRegistered", None);
    }

    // Follows `name`'s owner, once per name: its items and its host go with it.
    fn watch(&self, name: &str) {
        if self.watches.borrow().contains_key(name) {
            return;
        }
        let weak = self.weak.clone();
        let id = gio::bus_watch_name_on_connection(
            &self.connection,
            name,
            gio::BusNameWatcherFlags::NONE,
            |_, _, _| {},
            move |_, name| {
                if let Some(w) = weak.upgrade() {
                    w.vanished(name);
                }
            },
        );
        self.watches.borrow_mut().insert(name.to_owned(), id);
    }

    fn vanished(&self, name: &str) {
        if let Some(id) = self.watches.borrow_mut().remove(name) {
            gio::bus_unwatch_name(id);
        }
        let gone = self.registry.borrow_mut().remove_name(name);
        for id in gone {
            self.emit("StatusNotifierItemUnregistered", Some((id,).to_variant()));
        }
        let had_host = self.hosts.borrow().iter().any(|h| h == name);
        if had_host {
            self.hosts.borrow_mut().retain(|h| h != name);
            self.emit("StatusNotifierHostUnregistered", None);
        }
    }

    fn forget_all(&self) {
        for (_, id) in self.watches.borrow_mut().drain() {
            gio::bus_unwatch_name(id);
        }
        self.registry.replace(Registry::default());
        self.hosts.borrow_mut().clear();
    }

    fn emit(&self, signal: &str, args: Option<glib::Variant>) {
        let sent = self.connection.emit_signal(None, PATH, NAME, signal, args.as_ref());
        if let Err(e) = sent {
            log::warn!(target: "tray", "can't send {signal}: {e}");
        }
    }
}

impl Drop for Watcher {
    fn drop(&mut self) {
        self.forget_all();
        if let Some(id) = self.owner.take() {
            gio::bus_unown_name(id);
        }
        if let Some(id) = self.object.take() {
            let _ = self.connection.unregister_object(id);
        }
    }
}
