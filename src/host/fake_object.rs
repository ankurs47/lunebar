// A D-Bus object scripted by a test, for daemons whose interfaces Lunebar talks to (mako, dunst):
// registered from introspection XML, it answers each method with the value the test set, holds the
// properties the test set and announces them, and records every call. Values are GVariant text
// with its types (`([{'id': <uint32 1>}],)`), so a reply has the daemon's exact types.
use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use gtk::glib::variant::ToVariant;
use gtk::{gio, glib};

const PROPERTIES: &str = "org.freedesktop.DBus.Properties";

#[derive(Default)]
struct Script {
    replies: HashMap<String, glib::Variant>,
    properties: HashMap<String, glib::Variant>,
    calls: Vec<String>,
}

/// The first interface of `xml` at `path`; unregistered when dropped.
pub struct FakeObject {
    connection: gio::DBusConnection,
    registration: Option<gio::RegistrationId>,
    path: String,
    iface: String,
    script: Rc<RefCell<Script>>,
}

impl FakeObject {
    pub fn start(
        connection: &gio::DBusConnection,
        path: &str,
        xml: &str,
    ) -> Result<Self, glib::Error> {
        let node = gio::DBusNodeInfo::for_xml(xml)?;
        let info = node.interfaces().first().cloned().ok_or_else(|| failed("no interface"))?;
        let iface = info.name().to_string();
        let script = Rc::new(RefCell::new(Script::default()));
        let registration = Some(register(connection, path, &info, &script, &iface)?);
        let path = path.to_owned();
        Ok(Self { connection: connection.clone(), registration, path, iface, script })
    }

    /// What `method` answers from now on: the text of its out arguments' tuple.
    pub fn reply(&self, method: &str, text: &str) -> Result<(), glib::Error> {
        let value = glib::Variant::parse(None, text)?;
        self.script.borrow_mut().replies.insert(method.to_owned(), value);
        Ok(())
    }

    /// Sets a property and announces it: with its value, or (`invalidate`) by name only.
    pub fn set_property(
        &self,
        name: &str,
        text: &str,
        invalidate: bool,
    ) -> Result<(), glib::Error> {
        let value = glib::Variant::parse(None, text)?;
        self.script.borrow_mut().properties.insert(name.to_owned(), value.clone());
        announce(&self.connection, &self.path, &self.iface, name, &value, invalidate);
        Ok(())
    }

    /// Each call so far, as `Method (args)` or `set Name value`.
    pub fn calls(&self) -> Vec<String> {
        self.script.borrow().calls.clone()
    }
}

impl Drop for FakeObject {
    fn drop(&mut self) {
        if let Some(id) = self.registration.take() {
            let _ = self.connection.unregister_object(id);
        }
    }
}

fn register(
    connection: &gio::DBusConnection,
    path: &str,
    info: &gio::DBusInterfaceInfo,
    script: &Rc<RefCell<Script>>,
    iface: &str,
) -> Result<gio::RegistrationId, glib::Error> {
    let (calls, read, write) = (script.clone(), script.clone(), script.clone());
    let (owned_path, owned_iface) = (path.to_owned(), iface.to_owned());
    connection
        .register_object(path, info)
        .method_call(move |_, _, _, _, method, params, invocation| {
            answer(&calls, method, &params, invocation);
        })
        .property(move |_, _, _, _, name| {
            read.borrow().properties.get(name).cloned().unwrap_or_else(|| false.to_variant())
        })
        .set_property(move |connection, _, _, _, name, value| {
            let mut script = write.borrow_mut();
            script.calls.push(format!("set {name} {}", value.print(false)));
            script.properties.insert(name.to_owned(), value.clone());
            announce(&connection, &owned_path, &owned_iface, name, &value, false);
            true
        })
        .build()
}

fn answer(
    script: &RefCell<Script>,
    method: &str,
    params: &glib::Variant,
    invocation: gio::DBusMethodInvocation,
) {
    let reply = {
        let mut script = script.borrow_mut();
        script.calls.push(format!("{method} {}", params.print(false)));
        script.replies.get(method).cloned()
    };
    invocation.return_value(Some(&reply.unwrap_or_else(|| ().to_variant())));
}

fn announce(
    connection: &gio::DBusConnection,
    path: &str,
    iface: &str,
    name: &str,
    value: &glib::Variant,
    invalidate: bool,
) {
    let (changed, invalidated) = if invalidate {
        (HashMap::new(), vec![name.to_owned()])
    } else {
        (HashMap::from([(name.to_owned(), value.clone())]), Vec::new())
    };
    let params = (iface, changed, invalidated).to_variant();
    let _ = connection.emit_signal(None, path, PROPERTIES, "PropertiesChanged", Some(&params));
}

fn failed(message: &str) -> glib::Error {
    glib::Error::new(gio::IOErrorEnum::InvalidArgument, message)
}
