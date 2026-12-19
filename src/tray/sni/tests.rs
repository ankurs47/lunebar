// The real backend against a fake app on a private bus: the bar runs the watcher, the app
// registers by object path only (as Electron and libappindicator do), changes its title with
// `NewTitle` alone, fills its menu on `AboutToShow`, and goes away.
use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;
use std::sync::atomic::{AtomicUsize, Ordering};

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::{Sni, bus};
use crate::dbus::{Bus, Object};
use crate::source::Source;
use crate::testing::{PrivateBus, block_on, connect, on_main_context, run_until, temp_dir};
use crate::tray::{Backend, Request};

const ITEM_PATH: &str = "/org/ayatana/NotificationItem/test";
const MENU_PATH: &str = "/MenuBar";

const XML: &str = r#"<node>
  <interface name="org.kde.StatusNotifierItem">
    <method name="Activate"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
    <property name="Id" type="s" access="read"/>
    <property name="Title" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="IconName" type="s" access="read"/>
    <property name="IconPixmap" type="a(iiay)" access="read"/>
    <property name="Menu" type="o" access="read"/>
    <signal name="NewTitle"/>
  </interface>
  <interface name="com.canonical.dbusmenu">
    <method name="GetLayout">
      <arg type="i" direction="in"/><arg type="i" direction="in"/><arg type="as" direction="in"/>
      <arg type="u" direction="out"/><arg type="(ia{sv}av)" direction="out"/>
    </method>
    <method name="AboutToShow"><arg type="i" direction="in"/><arg type="b" direction="out"/></method>
    <method name="Event">
      <arg type="i" direction="in"/><arg type="s" direction="in"/>
      <arg type="v" direction="in"/><arg type="u" direction="in"/>
    </method>
  </interface>
</node>"#;

#[derive(Default)]
struct AppState {
    title: String,
    /// Its menu is filled on the first `AboutToShow`.
    filled: bool,
    calls: Vec<String>,
}

type Shared = Rc<RefCell<AppState>>;

fn export_app(connection: &gio::DBusConnection, state: &Shared) -> Vec<gio::RegistrationId> {
    let info = gio::DBusNodeInfo::for_xml(XML).expect("the XML");
    let item = info.lookup_interface("org.kde.StatusNotifierItem").expect("the item");
    let menu = info.lookup_interface("com.canonical.dbusmenu").expect("the menu");
    let (reads, calls, menu_calls) = (state.clone(), state.clone(), state.clone());
    let item = connection
        .register_object(ITEM_PATH, &item)
        .property(move |_, _, _, _, name| property(&reads.borrow(), name))
        .method_call(move |_, _, _, _, method, _, call| {
            calls.borrow_mut().calls.push(method.to_owned());
            call.return_value(None);
        })
        .build()
        .expect("the item exported");
    let menu = connection
        .register_object(MENU_PATH, &menu)
        .method_call(move |_, _, _, _, method, args, call| {
            let reply = menu_call(&mut menu_calls.borrow_mut(), method, &args);
            call.return_value(reply.as_ref());
        })
        .build()
        .expect("the menu exported");
    vec![item, menu]
}

fn property(state: &AppState, name: &str) -> glib::Variant {
    match name {
        "Id" => "test-app".to_variant(),
        "Title" => state.title.to_variant(),
        "Status" => "Active".to_variant(),
        "IconName" => "".to_variant(),
        "IconPixmap" => vec![(1i32, 1i32, vec![255u8, 255, 0, 0])].to_variant(),
        _ => glib::variant::ObjectPath::try_from(MENU_PATH).expect("a path").to_variant(),
    }
}

fn menu_call(state: &mut AppState, method: &str, args: &glib::Variant) -> Option<glib::Variant> {
    match method {
        "AboutToShow" => {
            let first = !state.filled;
            state.filled = true;
            Some((first,).to_variant())
        }
        "GetLayout" => Some((1u32, layout(state.filled)).to_variant()),
        _ => {
            let (id, event, _, _) = args.get::<(i32, String, glib::Variant, u32)>()?;
            state.calls.push(format!("{event} {id}"));
            None
        }
    }
}

fn layout(filled: bool) -> (i32, HashMap<String, glib::Variant>, Vec<glib::Variant>) {
    let entry = |id: i32, label: &str| {
        let props = HashMap::from([("label".to_owned(), label.to_variant())]);
        glib::Variant::from_variant(&(id, props, Vec::<glib::Variant>::new()).to_variant())
    };
    let children = if filled { vec![entry(1, "_Open"), entry(2, "_Quit")] } else { vec![] };
    (0, HashMap::new(), children)
}

fn register(app: &gio::DBusConnection) {
    let call = app.call_future(
        Some("org.kde.StatusNotifierWatcher"),
        "/StatusNotifierWatcher",
        "org.kde.StatusNotifierWatcher",
        "RegisterStatusNotifierItem",
        Some(&(ITEM_PATH,).to_variant()),
        None,
        gio::DBusCallFlags::NONE,
        5000,
    );
    glib::spawn_future_local(async move {
        call.await.expect("registered");
    });
}

#[test]
fn an_app_on_the_bus_is_hosted_followed_and_driven() {
    on_main_context(|| {
        // gio's futures are spawned on the context, which this thread must own.
        let context = glib::MainContext::default();
        let _owned = context.acquire().expect("the main context");
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let folder = temp_dir();
        let sni = Sni::on(&connect(&bus), folder.path().to_owned());
        assert!(run_until(|| sni.snapshot().available), "registered as a host");

        let app = connect(&bus);
        let state: Shared =
            Rc::new(RefCell::new(AppState { title: "One".into(), ..AppState::default() }));
        let _objects = export_app(&app, &state);
        register(&app);
        assert!(run_until(|| sni.snapshot().items.len() == 1), "the item listed");
        let item = sni.snapshot().items.remove(0);
        let unique = app.unique_name().expect("a unique name");
        assert_eq!(item.id, format!("{unique}{ITEM_PATH}"));
        assert_eq!(item.title.as_deref(), Some("One"));
        assert!(item.has_menu);
        let icon = item.icon.expect("the pixmap written out");
        assert!(icon.ends_with(".png") && std::path::Path::new(&icon).is_file(), "{icon}");

        state.borrow_mut().title = "Two".into();
        app.emit_signal(None, ITEM_PATH, "org.kde.StatusNotifierItem", "NewTitle", None)
            .expect("a signal");
        assert!(run_until(|| sni.snapshot().items[0].title.as_deref() == Some("Two")));

        let entries = block_on(sni.menu(&item.id, 0)).expect("a menu");
        let labels: Vec<&str> = entries.iter().map(|e| e.label.as_str()).collect();
        assert_eq!(labels, ["Open", "Quit"], "filled on AboutToShow");
        block_on(sni.send(Request::ClickMenu { item: item.id.clone(), entry: 2 }))
            .expect("a click");
        assert_eq!(block_on(sni.activate(&item.id)), Ok(true), "activated");
        let at = Object { name: &unique, path: ITEM_PATH, iface: "org.kde.StatusNotifierItem" };
        let missing = block_on(bus::call_if_known(&connect(&bus), at, "Missing", None));
        assert_eq!(missing, Ok(false), "a method the item hasn't");
        let error = block_on(sni.send(Request::SecondaryActivate(item.id.clone())));
        assert!(error.is_err(), "it has neither secondary method");
        let calls = state.borrow().calls.clone();
        assert!(calls.contains(&"opened 0".to_owned()), "{calls:?}");
        assert!(calls.contains(&"clicked 2".to_owned()), "{calls:?}");
        assert!(calls.contains(&"Activate".to_owned()), "{calls:?}");

        app.close_sync(gio::Cancellable::NONE).expect("closed");
        assert!(run_until(|| sni.snapshot().items.is_empty()), "the item went with its app");
    });
}

#[test]
fn a_running_watcher_is_used_and_taken_over_when_it_goes() {
    on_main_context(|| {
        let context = glib::MainContext::default();
        let _owned = context.acquire().expect("the main context");
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let (first_folder, second_folder) = (temp_dir(), temp_dir());
        let first = Sni::on(&connect(&bus), first_folder.path().to_owned());
        assert!(run_until(|| first.snapshot().available));
        let second = Sni::on(&connect(&bus), second_folder.path().to_owned());
        assert!(run_until(|| second.snapshot().available), "a host of the first's watcher");

        let app = connect(&bus);
        let state: Shared = Rc::new(RefCell::new(AppState::default()));
        let _objects = export_app(&app, &state);
        register(&app);
        assert!(run_until(|| second.snapshot().items.len() == 1));

        drop(first);
        assert!(run_until(|| second.snapshot().items.is_empty()), "the old watcher's list went");
        // Apps register again with whoever owns the name next.
        assert!(run_until(|| second.snapshot().available), "the second runs the watcher now");
        register(&app);
        assert!(run_until(|| second.snapshot().items.len() == 1), "listed by the new watcher");
    });
}

/// The method calls `connection` sends from now on, counted.
fn count_calls(connection: &gio::DBusConnection) -> std::sync::Arc<AtomicUsize> {
    let calls = std::sync::Arc::new(AtomicUsize::new(0));
    let counted = calls.clone();
    connection.add_filter(move |_, message, incoming| {
        if !incoming && message.message_type() == gio::DBusMessageType::MethodCall {
            counted.fetch_add(1, Ordering::Relaxed);
        }
        Some(message.clone())
    });
    calls
}

#[test]
fn an_item_whose_app_is_gone_is_given_up_on_the_first_answer() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let (host, app) = (connect(&bus), connect(&bus));
        let calls = count_calls(&host);
        let app_name = app.unique_name().expect("a unique name").to_string();
        drop(app);
        let read = block_on(bus::item_properties(&host, &app_name, ITEM_PATH, None));
        assert!(read.is_err_and(|e| !e.timed_out), "gone, not slow");
        assert_eq!(calls.load(Ordering::Relaxed), 1, "one call");
    });
}

/// Answers `connection`'s Properties calls as an app with a broken `GetAll` might: `GetAll` fails,
/// `Get` has only `Id` and `Menu` and answers `UnknownMethod` for the rest.
fn answer_as_a_broken_app(connection: &gio::DBusConnection) {
    connection.add_filter(|connection, message, incoming| {
        let properties = message.interface().as_deref() == Some(crate::dbus::PROPERTIES);
        if !incoming || message.message_type() != gio::DBusMessageType::MethodCall || !properties {
            return Some(message.clone());
        }
        let wanted = message.body().and_then(|b| b.get::<(String, String)>()).map(|(_, p)| p);
        let reply = match (message.member().as_deref(), wanted.as_deref()) {
            (Some("Get"), Some(property @ ("Id" | "Menu"))) => {
                let reply = message.new_method_reply();
                let value = glib::Variant::from_variant(&property.to_variant());
                reply.set_body(&(value,).to_variant());
                reply
            }
            (Some("GetAll"), _) => message.new_method_error_literal("org.x.Failed", "broken"),
            _ => message
                .new_method_error_literal("org.freedesktop.DBus.Error.UnknownMethod", "no such"),
        };
        let _ = connection.send_message(&reply, gio::DBusSendMessageFlags::NONE);
        None
    });
}

#[test]
fn an_item_read_one_by_one_keeps_what_it_read() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let (host, app) = (connect(&bus), connect(&bus));
        answer_as_a_broken_app(&app);
        let app_name = app.unique_name().expect("a unique name").to_string();
        let read = block_on(bus::item_properties(&host, &app_name, ITEM_PATH, None));
        let props = read.map(|(_, props)| props).map_err(|e| e.message).expect("read");
        let read = |name| props.get(name).and_then(|v: &glib::Variant| v.get::<String>());
        assert_eq!(read("Id").as_deref(), Some("Id"));
        assert_eq!(read("Menu").as_deref(), Some("Menu"), "read past the ones it hasn't");
    });
}

// Asking an item for the interface name it lacks isn't taken for its object being gone.
#[test]
fn an_item_with_only_the_other_interface_name_is_read() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let (host, app) = (connect(&bus), connect(&bus));
        let _objects = export_app(&app, &Rc::default());
        let app_name = app.unique_name().expect("a unique name").to_string();
        let other = Some(bus::ITEM_IFACES[1]);
        let read = block_on(bus::item_properties(&host, &app_name, ITEM_PATH, other));
        assert_eq!(read.ok().map(|(iface, _)| iface), Some(bus::ITEM_IFACES[0]));
    });
}

#[test]
fn an_item_whose_object_is_gone_is_given_up_on_the_first_answer() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let (host, app) = (connect(&bus), connect(&bus));
        let calls = count_calls(&host);
        let app_name = app.unique_name().expect("a unique name").to_string();
        let read = block_on(bus::item_properties(&host, &app_name, ITEM_PATH, None));
        assert!(read.is_err_and(|e| !e.timed_out), "gone, not slow");
        assert_eq!(calls.load(Ordering::Relaxed), 1, "one call");
    });
}

#[test]
fn a_removed_item_is_freed() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let (host, app) = (connect(&bus), connect(&bus));
        let folder = temp_dir();
        let sni = Sni::on(&host, folder.path().to_owned());
        let id = format!("{}{ITEM_PATH}", app.unique_name().expect("a unique name"));
        sni.add(&id);
        let proxy = sni.proxy(&id).expect("followed");
        let weak = Rc::downgrade(&proxy);
        drop(proxy);
        sni.remove(&id);
        assert!(run_until(|| weak.upgrade().is_none()), "the item and its read are freed");
    });
}

// A host not yet followed, with its icons under `root` as the bar lays them out.
fn unstarted(bus: &PrivateBus, root: &std::path::Path) -> Rc<Sni> {
    let folder = crate::tray::icon::folder_of(root, std::process::id());
    Sni::unstarted(Bus::Given(connect(bus)), root.to_owned(), folder)
}

#[test]
fn following_joins_the_bus_and_stopping_leaves_it() {
    on_main_context(|| {
        let context = glib::MainContext::default();
        let _owned = context.acquire().expect("the main context");
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let folder = temp_dir();
        let sni = unstarted(&bus, folder.path());
        assert!(!sni.snapshot().available, "not a host before it is followed");
        sni.follow(true);
        assert!(run_until(|| sni.snapshot().available), "registered as a host");
        sni.follow(false);
        assert!(!sni.snapshot().available && sni.snapshot().items.is_empty());
        assert!(sni.host().is_none(), "the host name is released");
        sni.follow(true);
        assert!(run_until(|| sni.snapshot().available), "joined again");
    });
}

#[test]
fn stopping_before_the_connect_task_runs_never_joins_the_bus() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        // What `fake_tray` does: the service follows the host, then swaps it out at once.
        let folder = temp_dir();
        let sni = unstarted(&bus, folder.path());
        sni.follow(true);
        sni.follow(false);
        let end = std::time::Instant::now() + std::time::Duration::from_millis(200);
        run_until(|| std::time::Instant::now() > end);
        assert!(sni.connection().is_none(), "the aborted connect task never ran");
        assert!(!sni.snapshot().available);
    });
}

#[test]
fn stopping_notifies_listeners_and_a_dropped_host_is_freed() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let folder = temp_dir();
        let sni = Sni::on(&connect(&bus), folder.path().to_owned());
        let calls = Rc::new(std::cell::Cell::new(0));
        let counted = calls.clone();
        sni.listen(Rc::new(move || counted.set(counted.get() + 1)));
        sni.follow(false);
        assert_eq!(calls.get(), 1, "listeners hear the host leave");
        assert!(sni.watcher.borrow().is_none());
        let weak = Rc::downgrade(&sni);
        drop(sni);
        assert!(weak.upgrade().is_none());
    });
}
