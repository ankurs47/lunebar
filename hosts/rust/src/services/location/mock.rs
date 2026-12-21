// A fake GeoClue on a private bus: a manager handing out one client, which answers `Start` with a
// fix, a refusal, or not at all, and counts its `Stop`s.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use gtk::gio;
use gtk::glib::variant::{ObjectPath, ToVariant};

use crate::platform::dbus::NameOwner;

const NAME: &str = "org.freedesktop.GeoClue2";
const CLIENT_PATH: &str = "/org/freedesktop/GeoClue2/Client/1";
const LOCATION_PATH: &str = "/org/freedesktop/GeoClue2/Location/1";

const XML: &str = r#"<node>
  <interface name="org.freedesktop.GeoClue2.Manager">
    <method name="GetClient"><arg type="o" direction="out"/></method>
  </interface>
  <interface name="org.freedesktop.GeoClue2.Client">
    <method name="Start"/>
    <method name="Stop"/>
    <signal name="LocationUpdated"><arg type="o"/><arg type="o"/></signal>
    <property name="DesktopId" type="s" access="readwrite"/>
    <property name="RequestedAccuracyLevel" type="u" access="readwrite"/>
    <property name="DistanceThreshold" type="u" access="readwrite"/>
  </interface>
  <interface name="org.freedesktop.GeoClue2.Location">
    <property name="Latitude" type="d" access="read"/>
    <property name="Longitude" type="d" access="read"/>
    <property name="Accuracy" type="d" access="read"/>
  </interface>
</node>"#;

/// How `Start` is answered.
#[derive(Clone, Copy)]
pub enum Answer {
    /// Started, then a location: (latitude, longitude, accuracy).
    Fix(f64, f64, f64),
    /// `AccessDenied`, as GeoClue answers an app it doesn't allow and no agent asked about.
    Refuse,
    /// No answer at all.
    Silent,
}

#[derive(Default)]
struct State {
    location: Cell<(f64, f64, f64)>,
    desktop_id: RefCell<String>,
    accuracy_level: Cell<u32>,
    distance_threshold: Cell<u32>,
    starts: Cell<u32>,
    stops: Cell<u32>,
    /// Started and not stopped since.
    active: Cell<bool>,
    held: RefCell<Vec<gio::DBusMethodInvocation>>,
}

pub struct FakeGeoClue {
    connection: gio::DBusConnection,
    registrations: Vec<gio::RegistrationId>,
    _name: NameOwner,
    state: Rc<State>,
}

impl FakeGeoClue {
    /// Registers the objects on `connection` and owns GeoClue's name, once it's held.
    pub fn start(connection: &gio::DBusConnection, answer: Answer) -> Self {
        let node = gio::DBusNodeInfo::for_xml(XML).expect("the XML");
        let iface = |name: &str| {
            node.lookup_interface(&format!("{NAME}.{name}")).expect("an interface in the XML")
        };
        let state = Rc::new(State::default());
        let registrations = vec![
            register(connection, "/org/freedesktop/GeoClue2/Manager", &iface("Manager"), {
                |_, _, invocation| invocation.return_value(Some(&(path(CLIENT_PATH),).to_variant()))
            }),
            register_client(connection, &iface("Client"), &state, answer),
            register_location(connection, &iface("Location"), &state),
        ];
        let owned = Rc::new(Cell::new(false));
        let held = owned.clone();
        let name = NameOwner::new(connection, NAME, move |owned| held.set(owned));
        assert!(crate::testing::run_until(|| owned.get()), "GeoClue's name is owned");
        Self { connection: connection.clone(), registrations, _name: name, state }
    }

    /// Moves to a new location and says so.
    pub fn move_to(&self, latitude: f64, longitude: f64, accuracy: f64) {
        self.state.location.set((latitude, longitude, accuracy));
        updated(&self.connection);
    }

    pub fn desktop_id(&self) -> String {
        self.state.desktop_id.borrow().clone()
    }

    pub fn accuracy_level(&self) -> u32 {
        self.state.accuracy_level.get()
    }

    pub fn distance_threshold(&self) -> u32 {
        self.state.distance_threshold.get()
    }

    /// Answers the `Start`s held by `Answer::Silent`: started, as GeoClue does once the agent or
    /// its config allows the app, even after a `Stop` that came meanwhile.
    pub fn start_held(&self) {
        for invocation in self.state.held.take() {
            self.state.active.set(true);
            invocation.return_value(None);
        }
    }

    pub fn active(&self) -> bool {
        self.state.active.get()
    }

    pub fn starts(&self) -> u32 {
        self.state.starts.get()
    }

    pub fn stops(&self) -> u32 {
        self.state.stops.get()
    }
}

impl Drop for FakeGeoClue {
    fn drop(&mut self) {
        for id in self.registrations.drain(..) {
            let _ = self.connection.unregister_object(id);
        }
    }
}

type Method = Box<dyn Fn(&gio::DBusConnection, &str, gio::DBusMethodInvocation)>;

fn register(
    connection: &gio::DBusConnection,
    at: &str,
    info: &gio::DBusInterfaceInfo,
    method: impl Fn(&gio::DBusConnection, &str, gio::DBusMethodInvocation) + 'static,
) -> gio::RegistrationId {
    let method: Method = Box::new(method);
    connection
        .register_object(at, info)
        .method_call(move |connection, _, _, _, name, _, invocation| {
            method(&connection, name, invocation);
        })
        .build()
        .expect("registered")
}

fn register_client(
    connection: &gio::DBusConnection,
    info: &gio::DBusInterfaceInfo,
    state: &Rc<State>,
    answer: Answer,
) -> gio::RegistrationId {
    let (calls, read, written) = (state.clone(), state.clone(), state.clone());
    connection
        .register_object(CLIENT_PATH, info)
        .method_call(move |connection, _, _, _, method, _, invocation| {
            client_call(&connection, &calls, answer, method, invocation);
        })
        .property(move |_, _, _, _, property| match property {
            "DesktopId" => read.desktop_id.borrow().to_variant(),
            "DistanceThreshold" => read.distance_threshold.get().to_variant(),
            _ => read.accuracy_level.get().to_variant(),
        })
        .set_property(move |_, _, _, _, property, value| {
            match property {
                "DesktopId" => *written.desktop_id.borrow_mut() = value.get().unwrap_or_default(),
                "DistanceThreshold" => {
                    written.distance_threshold.set(value.get().unwrap_or_default());
                }
                _ => written.accuracy_level.set(value.get().unwrap_or_default()),
            }
            true
        })
        .build()
        .expect("registered")
}

fn client_call(
    connection: &gio::DBusConnection,
    state: &State,
    answer: Answer,
    method: &str,
    invocation: gio::DBusMethodInvocation,
) {
    if method == "Start" {
        state.starts.set(state.starts.get() + 1);
    }
    match (method, answer) {
        ("Stop", _) => {
            state.stops.set(state.stops.get() + 1);
            state.active.set(false);
            invocation.return_value(None);
        }
        (_, Answer::Fix(latitude, longitude, accuracy)) => {
            state.active.set(true);
            state.location.set((latitude, longitude, accuracy));
            invocation.return_value(None);
            updated(connection);
        }
        (_, Answer::Refuse) => invocation.return_dbus_error(
            "org.freedesktop.DBus.Error.AccessDenied",
            "'lunebar' disallowed, no agent for UID 1000",
        ),
        (_, Answer::Silent) => state.held.borrow_mut().push(invocation),
    }
}

fn register_location(
    connection: &gio::DBusConnection,
    info: &gio::DBusInterfaceInfo,
    state: &Rc<State>,
) -> gio::RegistrationId {
    let state = state.clone();
    connection
        .register_object(LOCATION_PATH, info)
        .property(move |_, _, _, _, property| {
            let (latitude, longitude, accuracy) = state.location.get();
            match property {
                "Latitude" => latitude,
                "Longitude" => longitude,
                _ => accuracy,
            }
            .to_variant()
        })
        .build()
        .expect("registered")
}

fn updated(connection: &gio::DBusConnection) {
    let args = (path("/"), path(LOCATION_PATH)).to_variant();
    let iface = "org.freedesktop.GeoClue2.Client";
    let _ = connection.emit_signal(None, CLIENT_PATH, iface, "LocationUpdated", Some(&args));
}

fn path(p: &str) -> ObjectPath {
    ObjectPath::try_from(p).expect("an object path")
}
