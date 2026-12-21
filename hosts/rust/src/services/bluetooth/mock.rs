// A fake BlueZ on a private bus: an ObjectManager at `/`, the adapter `hci0` and the devices a test
// adds, each interface with its properties, announced as BlueZ does when they change or an object
// comes or goes. Methods act as BlueZ confirms them (`Connect` sets `Connected`, ...); a test can
// make a method fail, or hold its calls to answer them later. Every call is recorded.
use std::cell::{Cell, RefCell};
use std::collections::{BTreeMap, HashMap};
use std::rc::{Rc, Weak};

use gtk::gio;
use gtk::glib::{self, variant::ObjectPath, variant::ToVariant};

use crate::platform::dbus::NameOwner;

pub const ADAPTER: &str = "/org/bluez/hci0";
const PROPERTIES: &str = "org.freedesktop.DBus.Properties";
const MANAGER: &str = "org.freedesktop.DBus.ObjectManager";

const XML: &str = r#"<node>
  <interface name="org.freedesktop.DBus.ObjectManager">
    <method name="GetManagedObjects"><arg type="a{oa{sa{sv}}}" direction="out"/></method>
    <signal name="InterfacesAdded"><arg type="o"/><arg type="a{sa{sv}}"/></signal>
    <signal name="InterfacesRemoved"><arg type="o"/><arg type="as"/></signal>
  </interface>
  <interface name="org.bluez.Adapter1">
    <method name="StartDiscovery"/>
    <method name="StopDiscovery"/>
    <method name="RemoveDevice"><arg type="o" direction="in"/></method>
    <property name="Address" type="s" access="read"/>
    <property name="Powered" type="b" access="readwrite"/>
    <property name="Discovering" type="b" access="read"/>
  </interface>
  <interface name="org.bluez.Device1">
    <method name="Connect"/>
    <method name="Disconnect"/>
    <method name="Pair"/>
    <property name="Address" type="s" access="read"/>
    <property name="Adapter" type="o" access="read"/>
    <property name="Name" type="s" access="read"/>
    <property name="Alias" type="s" access="read"/>
    <property name="Icon" type="s" access="read"/>
    <property name="Paired" type="b" access="read"/>
    <property name="Trusted" type="b" access="readwrite"/>
    <property name="Connected" type="b" access="read"/>
  </interface>
  <interface name="org.bluez.Battery1">
    <property name="Percentage" type="y" access="read"/>
  </interface>
</node>"#;

type Props = HashMap<String, glib::Variant>;

#[derive(Default)]
struct Object {
    interfaces: BTreeMap<String, Props>,
    registrations: Vec<gio::RegistrationId>,
}

#[derive(Default)]
struct State {
    objects: RefCell<BTreeMap<String, Object>>,
    calls: RefCell<Vec<String>>,
    /// Methods that fail from now on, with BlueZ's message.
    failing: RefCell<HashMap<String, String>>,
    /// Methods whose calls wait for `release`, and the calls waiting.
    holding: RefCell<Vec<String>>,
    held: RefCell<Vec<(String, String, gio::DBusMethodInvocation)>>,
    weak: RefCell<Weak<State>>,
    connection: RefCell<Option<gio::DBusConnection>>,
}

pub struct FakeBluez {
    state: Rc<State>,
    manager: Option<gio::RegistrationId>,
    _name: NameOwner,
    owned: Rc<Cell<bool>>,
}

impl FakeBluez {
    /// Registers the manager and a powered `hci0` on `connection`, and owns BlueZ's name once it's
    /// held.
    pub fn start(connection: &gio::DBusConnection) -> Self {
        let state = Rc::new(State::default());
        state.weak.replace(Rc::downgrade(&state));
        state.connection.replace(Some(connection.clone()));
        let manager = register_manager(connection, &state);
        let props = |powered: bool| -> Props {
            Props::from([
                ("Address".into(), "00:00:00:00:00:AA".to_variant()),
                ("Powered".into(), powered.to_variant()),
                ("Discovering".into(), false.to_variant()),
            ])
        };
        state.add(ADAPTER, "org.bluez.Adapter1", props(true));
        let owned = Rc::new(Cell::new(false));
        let held = owned.clone();
        let name = NameOwner::new(connection, "org.bluez", move |o| held.set(o));
        assert!(crate::testing::run_until(|| owned.get()), "BlueZ's name is owned");
        Self { state, manager: Some(manager), _name: name, owned }
    }

    /// Adds a device on `hci0`, `name` its own (`None`: a scan result without one), and returns
    /// its path.
    pub fn add_device(&self, address: &str, name: Option<&str>, paired: bool) -> String {
        let path = format!("{ADAPTER}/dev_{}", address.replace(':', "_"));
        let mut props = Props::from([
            ("Address".into(), address.to_variant()),
            ("Adapter".into(), object_path(ADAPTER).to_variant()),
            (
                "Alias".into(),
                name.map_or_else(|| address.replace(':', "-"), str::to_owned).to_variant(),
            ),
            ("Paired".into(), paired.to_variant()),
            ("Trusted".into(), paired.to_variant()),
            ("Connected".into(), false.to_variant()),
        ]);
        if let Some(name) = name {
            props.insert("Name".into(), name.to_variant());
        }
        self.state.add(&path, "org.bluez.Device1", props);
        path
    }

    /// Adds `Battery1` to the device at `path`.
    pub fn add_battery(&self, path: &str, percent: u8) {
        let props = Props::from([("Percentage".into(), percent.to_variant())]);
        self.state.add(path, "org.bluez.Battery1", props);
    }

    /// Sets a property and announces it.
    pub fn set(&self, path: &str, iface: &str, name: &str, value: glib::Variant) {
        self.state.set(path, iface, name, value);
    }

    pub fn property(&self, path: &str, iface: &str, name: &str) -> Option<glib::Variant> {
        let objects = self.state.objects.borrow();
        objects.get(path)?.interfaces.get(iface)?.get(name).cloned()
    }

    /// `method` fails with `message` from now on.
    pub fn fail(&self, method: &str, message: &str) {
        self.state.failing.borrow_mut().insert(method.into(), message.into());
    }

    /// Calls to `method` wait for `release`.
    pub fn hold(&self, method: &str) {
        self.state.holding.borrow_mut().push(method.into());
    }

    /// Answers the oldest held call, as if it had gone through; later calls are still held.
    pub fn release(&self) {
        let oldest = {
            let mut held = self.state.held.borrow_mut();
            (!held.is_empty()).then(|| held.remove(0))
        };
        if let Some((path, method, invocation)) = oldest {
            self.state.answer(&path, &method, invocation);
        }
    }

    /// Each call so far, as `Method path`.
    pub fn calls(&self) -> Vec<String> {
        self.state.calls.borrow().clone()
    }

    pub fn owned(&self) -> bool {
        self.owned.get()
    }
}

impl Drop for FakeBluez {
    fn drop(&mut self) {
        let Some(connection) = self.state.connection.take() else { return };
        for (_, object) in self.state.objects.take() {
            object.registrations.into_iter().for_each(|id| drop(connection.unregister_object(id)));
        }
        if let Some(id) = self.manager.take() {
            let _ = connection.unregister_object(id);
        }
    }
}

impl State {
    fn connection(&self) -> gio::DBusConnection {
        self.connection.borrow().clone().expect("the fake runs")
    }

    fn add(&self, path: &str, iface: &str, props: Props) {
        let registration = register(&self.connection(), path, iface, &self.weak.borrow());
        let mut objects = self.objects.borrow_mut();
        let object = objects.entry(path.into()).or_default();
        object.interfaces.insert(iface.into(), props.clone());
        object.registrations.push(registration);
        drop(objects);
        let added = HashMap::from([(iface.to_owned(), props)]);
        self.emit("/", MANAGER, "InterfacesAdded", (object_path(path), added).to_variant());
    }

    fn remove(&self, path: &str) {
        let Some(object) = self.objects.borrow_mut().remove(path) else { return };
        let connection = self.connection();
        object.registrations.into_iter().for_each(|id| drop(connection.unregister_object(id)));
        let ifaces: Vec<String> = object.interfaces.into_keys().collect();
        self.emit("/", MANAGER, "InterfacesRemoved", (object_path(path), ifaces).to_variant());
    }

    fn set(&self, path: &str, iface: &str, name: &str, value: glib::Variant) {
        {
            let mut objects = self.objects.borrow_mut();
            let props = objects.get_mut(path).and_then(|o| o.interfaces.get_mut(iface));
            let Some(props) = props else { return };
            props.insert(name.into(), value.clone());
        }
        let changed = HashMap::from([(name.to_owned(), value)]);
        let args = (iface, changed, Vec::<String>::new()).to_variant();
        self.emit(path, PROPERTIES, "PropertiesChanged", args);
    }

    fn get(&self, path: &str, iface: &str, name: &str) -> Option<glib::Variant> {
        let objects = self.objects.borrow();
        objects.get(path)?.interfaces.get(iface)?.get(name).cloned()
    }

    fn emit(&self, path: &str, iface: &str, signal: &str, args: glib::Variant) {
        let _ = self.connection().emit_signal(None, path, iface, signal, Some(&args));
    }

    fn call(
        &self,
        path: &str,
        method: &str,
        args: &glib::Variant,
        invocation: gio::DBusMethodInvocation,
    ) {
        self.calls.borrow_mut().push(format!("{method} {path}"));
        if let Some(message) = self.failing.borrow().get(method) {
            return invocation.return_dbus_error("org.bluez.Error.Failed", message);
        }
        if method == "RemoveDevice" {
            if let Some((device,)) = args.get::<(ObjectPath,)>() {
                self.remove(device.as_str());
            }
            return invocation.return_value(None);
        }
        if self.holding.borrow().iter().any(|m| m == method) {
            return self.held.borrow_mut().push((path.into(), method.into(), invocation));
        }
        self.answer(path, method, invocation);
    }

    // What the method does once it goes through.
    fn answer(&self, path: &str, method: &str, invocation: gio::DBusMethodInvocation) {
        let (iface, property, value) = match method {
            "StartDiscovery" => ("org.bluez.Adapter1", "Discovering", true),
            "StopDiscovery" => ("org.bluez.Adapter1", "Discovering", false),
            "Connect" => ("org.bluez.Device1", "Connected", true),
            "Disconnect" => ("org.bluez.Device1", "Connected", false),
            _ => ("org.bluez.Device1", "Paired", true),
        };
        self.set(path, iface, property, value.to_variant());
        invocation.return_value(None);
    }

    // A write from a client: powering off also ends discovery, as BlueZ does.
    fn write(&self, path: &str, iface: &str, name: &str, value: glib::Variant) {
        self.calls.borrow_mut().push(format!("set {name} {path} {value}"));
        if name == "Powered" && value.get() == Some(false) {
            self.set(path, iface, "Discovering", false.to_variant());
        }
        self.set(path, iface, name, value);
    }
}

fn info(iface: &str) -> gio::DBusInterfaceInfo {
    let node = gio::DBusNodeInfo::for_xml(XML).expect("the XML");
    node.lookup_interface(iface).expect("an interface in the XML")
}

fn register(
    connection: &gio::DBusConnection,
    path: &str,
    iface: &str,
    state: &Weak<State>,
) -> gio::RegistrationId {
    let (calls, reads, writes) = (state.clone(), state.clone(), state.clone());
    connection
        .register_object(path, &info(iface))
        .method_call(move |_, _, path, _, method, args, invocation| {
            if let Some(s) = calls.upgrade() {
                s.call(path, method, &args, invocation);
            }
        })
        .property(move |_, _, path, iface, name| {
            let value = reads.upgrade().and_then(|s| s.get(path, iface, name));
            value.unwrap_or_else(|| "".to_variant())
        })
        .set_property(move |_, _, path, iface, name, value| {
            writes.upgrade().map(|s| s.write(path, iface, name, value)).is_some()
        })
        .build()
        .expect("registered")
}

fn register_manager(connection: &gio::DBusConnection, state: &Rc<State>) -> gio::RegistrationId {
    let weak = Rc::downgrade(state);
    connection
        .register_object("/", &info(MANAGER))
        .method_call(move |_, _, _, _, _, _, invocation| {
            let Some(state) = weak.upgrade() else { return };
            let objects: HashMap<ObjectPath, BTreeMap<String, Props>> = state
                .objects
                .borrow()
                .iter()
                .map(|(path, o)| (object_path(path), o.interfaces.clone()))
                .collect();
            invocation.return_value(Some(&(objects,).to_variant()));
        })
        .build()
        .expect("registered")
}

fn object_path(p: &str) -> ObjectPath {
    ObjectPath::try_from(p).expect("an object path")
}
