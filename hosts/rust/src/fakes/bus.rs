// A private D-Bus bus and a service on it, for tests: Rust tests and `lunebar --test` (whose
// `bar.dbus` it stands behind; bridge/testing.rs). Compiled always, as the test runner is part of
// the binary.
use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::rc::Rc;

use gtk::glib::variant::ToVariant;
use gtk::{gio, glib};

use crate::platform::dbus::NameOwner;

pub const NAME: &str = "org.lunebar.Test";
pub const PATH: &str = "/org/lunebar/Test";
/// Where its ObjectManager is; `PATH` is its one object.
pub const MANAGER_PATH: &str = "/org/lunebar";

const XML: &str = r#"<node>
  <interface name="org.lunebar.Test">
    <method name="Add">
      <arg type="i" direction="in"/><arg type="i" direction="in"/><arg type="i" direction="out"/>
    </method>
    <method name="Pair">
      <arg type="s" direction="in"/><arg type="s" direction="out"/><arg type="u" direction="out"/>
    </method>
    <method name="Emit"><arg type="s" direction="in"/></method>
    <method name="Fail"/>
    <method name="GetServerInformation">
      <arg type="s" direction="out"/><arg type="s" direction="out"/>
      <arg type="s" direction="out"/><arg type="s" direction="out"/>
    </method>
    <signal name="Ping"><arg type="s"/></signal>
    <property name="Count" type="u" access="readwrite"/>
    <property name="Name" type="s" access="read"/>
  </interface>
  <interface name="org.freedesktop.DBus.ObjectManager">
    <method name="GetManagedObjects"><arg type="a{oa{sa{sv}}}" direction="out"/></method>
    <signal name="InterfacesAdded"><arg type="o"/><arg type="a{sa{sv}}"/></signal>
    <signal name="InterfacesRemoved"><arg type="o"/><arg type="as"/></signal>
  </interface>
</node>"#;

/// A private session bus from `dbus-daemon`, stopped when dropped. Nothing in the process's
/// environment points at it: connections are made to its address.
pub struct PrivateBus {
    daemon: std::process::Child,
    address: String,
}

impl PrivateBus {
    /// `None` when `dbus-daemon` can't be run.
    pub fn start() -> Option<Self> {
        use std::io::BufRead;
        let mut daemon = std::process::Command::new("dbus-daemon")
            .args(["--session", "--nofork", "--print-address=1"])
            .stdout(std::process::Stdio::piped())
            .spawn()
            .ok()?;
        let mut address = String::new();
        let read =
            daemon.stdout.take().map(|out| std::io::BufReader::new(out).read_line(&mut address));
        // Made first, so a daemon that never printed its address is stopped and reaped.
        let bus = Self { daemon, address: address.trim().to_owned() };
        (matches!(read, Some(Ok(_))) && !bus.address.is_empty()).then_some(bus)
    }

    /// A new connection to the bus, as a client.
    pub async fn connect(&self) -> Result<gio::DBusConnection, glib::Error> {
        let flags = gio::DBusConnectionFlags::AUTHENTICATION_CLIENT
            | gio::DBusConnectionFlags::MESSAGE_BUS_CONNECTION;
        gio::DBusConnection::for_address_future(&self.address, flags, None).await
    }
}

impl Drop for PrivateBus {
    fn drop(&mut self) {
        let _ = self.daemon.kill();
        let _ = self.daemon.wait();
    }
}

/// `org.lunebar.Test` at `PATH`: `Add(i, i) -> i`, `Pair(s) -> (s, u)` (the text and its length),
/// `Emit(s)` (sends `Ping(s)`), `Fail()`, `GetServerInformation() -> (s, s, s, s)` as a
/// notification daemon's (the name `set_server` gave, `test` until then), a writable `Count` and
/// a read-only `Name`; and an ObjectManager at `MANAGER_PATH`. Its registrations end when dropped.
pub struct FakeService {
    connection: gio::DBusConnection,
    registrations: Vec<gio::RegistrationId>,
    name: RefCell<Option<NameOwner>>,
    count: Rc<Cell<u32>>,
    server: Rc<RefCell<String>>,
}

impl FakeService {
    /// Registers the objects on `connection`; the name is owned with `own_name`.
    pub fn start(connection: &gio::DBusConnection) -> Result<Self, glib::Error> {
        let node = gio::DBusNodeInfo::for_xml(XML)?;
        let count = Rc::new(Cell::new(0));
        let server = Rc::new(RefCell::new("test".to_owned()));
        let test = node.lookup_interface(NAME).ok_or_else(|| missing(NAME))?;
        let manager_iface = "org.freedesktop.DBus.ObjectManager";
        let manager = node.lookup_interface(manager_iface).ok_or_else(|| missing(manager_iface))?;
        let registrations = vec![
            register_test(connection, &test, &count, &server)?,
            connection
                .register_object(MANAGER_PATH, &manager)
                .method_call(managed_objects(count.clone()))
                .build()?,
        ];
        let name = RefCell::default();
        Ok(Self { connection: connection.clone(), registrations, name, count, server })
    }

    /// The server name `GetServerInformation` answers.
    pub fn set_server(&self, name: &str) {
        name.clone_into(&mut self.server.borrow_mut());
    }

    /// Takes `NAME`, or gives it up.
    pub fn own_name(&self, owned: bool) {
        self.name.take();
        if owned {
            self.name.replace(Some(NameOwner::new(&self.connection, NAME, |_| {})));
        }
    }

    /// Sets `Count` as a client would, announcing it.
    pub fn set_count(&self, count: u32) {
        set_count(&self.connection, &self.count, count);
    }
}

impl Drop for FakeService {
    fn drop(&mut self) {
        self.own_name(false);
        for id in self.registrations.drain(..) {
            let _ = self.connection.unregister_object(id);
        }
    }
}

fn missing(iface: &str) -> glib::Error {
    glib::Error::new(gio::IOErrorEnum::NotFound, &format!("no {iface} in the XML"))
}

fn register_test(
    connection: &gio::DBusConnection,
    info: &gio::DBusInterfaceInfo,
    count: &Rc<Cell<u32>>,
    server: &Rc<RefCell<String>>,
) -> Result<gio::RegistrationId, glib::Error> {
    let (read, write, server) = (count.clone(), count.clone(), server.clone());
    connection
        .register_object(PATH, info)
        .method_call(move |connection, _, _, _, method, params, invocation| {
            if method == "GetServerInformation" {
                let info = (server.borrow().clone(), "lunebar", "0", "1.2").to_variant();
                invocation.return_value(Some(&info));
            } else {
                answer(&connection, method, &params, invocation);
            }
        })
        .property(move |_, _, _, _, property| match property {
            "Count" => read.get().to_variant(),
            _ => "test".to_variant(),
        })
        .set_property(move |connection, _, _, _, _, value| match value.get::<u32>() {
            Some(n) => {
                set_count(&connection, &write, n);
                true
            }
            None => false,
        })
        .build()
}

fn answer(
    connection: &gio::DBusConnection,
    method: &str,
    params: &glib::Variant,
    invocation: gio::DBusMethodInvocation,
) {
    match method {
        "Add" => {
            let (a, b) = params.get::<(i32, i32)>().unwrap_or_default();
            invocation.return_value(Some(&(a + b,).to_variant()));
        }
        "Pair" => {
            let (text,) = params.get::<(String,)>().unwrap_or_default();
            let length = u32::try_from(text.len()).unwrap_or(u32::MAX);
            invocation.return_value(Some(&(text, length).to_variant()));
        }
        "Emit" => {
            let _ = connection.emit_signal(None, PATH, NAME, "Ping", Some(params));
            invocation.return_value(None);
        }
        _ => invocation.return_dbus_error("org.lunebar.Error.Failed", "it failed"),
    }
}

fn set_count(connection: &gio::DBusConnection, count: &Cell<u32>, value: u32) {
    count.set(value);
    let changed = HashMap::from([("Count", value.to_variant())]);
    let params = (NAME, changed, Vec::<String>::new()).to_variant();
    let properties = "org.freedesktop.DBus.Properties";
    let _ = connection.emit_signal(None, PATH, properties, "PropertiesChanged", Some(&params));
}

/// `GetManagedObjects`: the one object, with its properties.
fn managed_objects(
    count: Rc<Cell<u32>>,
) -> impl Fn(
    gio::DBusConnection,
    Option<&str>,
    &str,
    Option<&str>,
    &str,
    glib::Variant,
    gio::DBusMethodInvocation,
) + 'static {
    move |_, _, _, _, _, _, invocation| {
        let properties =
            HashMap::from([("Count", count.get().to_variant()), ("Name", "test".to_variant())]);
        let interfaces = HashMap::from([(NAME, properties)]);
        let path = glib::variant::ObjectPath::try_from(PATH.to_owned());
        let objects = path.map(|path| HashMap::from([(path, interfaces)])).unwrap_or_default();
        invocation.return_value(Some(&(objects,).to_variant()));
    }
}
