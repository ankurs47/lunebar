// Fakes for desktop notifications: a notification daemon on a private bus, for
// `dbus::notifier::DesktopNotifier`, and a `Notifier` that records its calls and answers when told.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use gtk::gio;
use gtk::glib::variant::ToVariant;

use crate::platform::dbus::NameOwner;
use crate::platform::dbus::notifier::{Notifier, Shown};

const NAME: &str = "org.freedesktop.Notifications";

const XML: &str = r#"<node>
  <interface name="org.freedesktop.Notifications">
    <method name="Notify">
      <arg type="s" direction="in"/><arg type="u" direction="in"/><arg type="s" direction="in"/>
      <arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="as" direction="in"/>
      <arg type="a{sv}" direction="in"/><arg type="i" direction="in"/>
      <arg type="u" direction="out"/>
    </method>
    <method name="CloseNotification"><arg type="u" direction="in"/></method>
    <method name="GetCapabilities"><arg type="as" direction="out"/></method>
  </interface>
</node>"#;

/// A call a notifier got.
#[derive(Clone, Debug, PartialEq)]
pub enum Call {
    Notify { replaces: u32, summary: String, body: String },
    Close(u32),
}

/// A notification daemon: `Notify` answers `replaces_id`, or the next new id from 1, and
/// `GetCapabilities` the ones it was started with. It records the `Notify`s and closes.
pub struct FakeDaemon {
    connection: gio::DBusConnection,
    registration: Option<gio::RegistrationId>,
    _name: NameOwner,
    owned: Rc<Cell<bool>>,
    calls: Rc<RefCell<Vec<Call>>>,
}

impl FakeDaemon {
    /// Registers the daemon on `connection` and asks for its name; see `owns_name`.
    pub fn start(connection: &gio::DBusConnection, capabilities: &[&str]) -> Self {
        let node = gio::DBusNodeInfo::for_xml(XML).expect("the XML");
        let info = node.lookup_interface(NAME).expect("the interface");
        let calls = Rc::new(RefCell::new(Vec::new()));
        let sink = calls.clone();
        let next = Cell::new(0_u32);
        let capabilities: Vec<String> = capabilities.iter().map(|&c| c.to_owned()).collect();
        let registration = connection
            .register_object("/org/freedesktop/Notifications", &info)
            .method_call(move |_, _, _, _, method, params, invocation| {
                if method == "GetCapabilities" {
                    return invocation.return_value(Some(&(capabilities.clone(),).to_variant()));
                }
                let (call, reply) = answer(method, &params, &next);
                sink.borrow_mut().push(call);
                invocation.return_value(reply.as_ref());
            })
            .build()
            .expect("registered");
        let owned = Rc::new(Cell::new(false));
        let held = owned.clone();
        let name = NameOwner::new(connection, NAME, move |owned| held.set(owned));
        Self {
            connection: connection.clone(),
            registration: Some(registration),
            _name: name,
            owned,
            calls,
        }
    }

    pub fn owns_name(&self) -> bool {
        self.owned.get()
    }

    pub fn calls(&self) -> Vec<Call> {
        self.calls.borrow().clone()
    }
}

fn answer(
    method: &str,
    params: &gtk::glib::Variant,
    next: &Cell<u32>,
) -> (Call, Option<gtk::glib::Variant>) {
    if method == "CloseNotification" {
        let (id,) = params.get::<(u32,)>().unwrap_or_default();
        return (Call::Close(id), None);
    }
    let (replaces, summary, body) =
        (params.child_get::<u32>(1), params.child_get::<String>(3), params.child_get(4));
    let id = if replaces == 0 { next.get() + 1 } else { replaces };
    next.set(next.get().max(id));
    (Call::Notify { replaces, summary, body }, Some((id,).to_variant()))
}

impl Drop for FakeDaemon {
    fn drop(&mut self) {
        if let Some(id) = self.registration.take() {
            let _ = self.connection.unregister_object(id);
        }
    }
}

/// A `Notifier` that records its calls; a `show` waits for `answer` to get its id.
#[derive(Default)]
pub struct FakeNotifier {
    calls: RefCell<Vec<Call>>,
    waiting: RefCell<Vec<Shown>>,
}

impl FakeNotifier {
    pub fn calls(&self) -> Vec<Call> {
        self.calls.borrow().clone()
    }

    /// Answers the oldest waiting `show` with `id`.
    pub fn answer(&self, id: u32) {
        let shown = self.waiting.borrow_mut().remove(0);
        shown(id);
    }

    pub fn waiting(&self) -> usize {
        self.waiting.borrow().len()
    }
}

impl Notifier for FakeNotifier {
    fn show(&self, replaces: u32, summary: &str, body: &str, shown: Shown) {
        let call = Call::Notify { replaces, summary: summary.into(), body: body.into() };
        self.calls.borrow_mut().push(call);
        self.waiting.borrow_mut().push(shown);
    }

    fn close(&self, id: u32) {
        self.calls.borrow_mut().push(Call::Close(id));
    }
}
