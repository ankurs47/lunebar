// Following a bus name's owner, until dropped.
use std::cell::RefCell;
use std::rc::Rc;
use std::time::Duration;

use gtk::{gio, glib};

const CONNECT_TIMEOUT: Duration = Duration::from_secs(5);

/// Calls its function with the name's owner (`None` without one): once when known, then on each
/// change.
pub struct NameWatch {
    id: Rc<RefCell<Option<gio::WatcherId>>>,
    connecting: Option<glib::JoinHandle<()>>,
}

impl NameWatch {
    pub fn new(
        connection: &gio::DBusConnection,
        name: &str,
        f: impl Fn(Option<&str>) + 'static,
    ) -> Self {
        let id = watch_on(connection, name, f);
        Self { id: Rc::new(RefCell::new(Some(id))), connecting: None }
    }

    /// A watch that never calls.
    pub fn none() -> Self {
        Self { id: Rc::default(), connecting: None }
    }

    /// As `new`, on the `bus` connection GIO shares; a bus that can't be reached has no owner.
    // Not `gio::bus_watch_name`: gio-rs unwraps the NULL connection GLib passes to "vanished"
    // when it can't connect, which aborts inside a C callback (#253).
    pub fn on_bus(bus: gio::BusType, name: &str, f: impl Fn(Option<&str>) + 'static) -> Self {
        let id = Rc::new(RefCell::new(None));
        let weak = Rc::downgrade(&id);
        let name = name.to_owned();
        let connecting = glib::spawn_future_local(async move {
            let connected = connect(bus).await;
            let Some(id) = weak.upgrade() else { return };
            match connected {
                Ok(connection) => _ = id.replace(Some(watch_on(&connection, &name, f))),
                Err(e) => {
                    log::debug!(target: "dbus", "no {bus:?} bus to watch {name} on: {e}");
                    f(None);
                }
            }
        });
        Self { id, connecting: Some(connecting) }
    }
}

async fn connect(bus: gio::BusType) -> Result<gio::DBusConnection, String> {
    match glib::future_with_timeout(CONNECT_TIMEOUT, gio::bus_get_future(bus)).await {
        Ok(connected) => connected.map_err(|e| e.to_string()),
        Err(_) => Err("no answer".into()),
    }
}

fn watch_on(
    connection: &gio::DBusConnection,
    name: &str,
    f: impl Fn(Option<&str>) + 'static,
) -> gio::WatcherId {
    let (appeared, vanished) = callbacks(f);
    let flags = gio::BusNameWatcherFlags::NONE;
    gio::bus_watch_name_on_connection(connection, name, flags, appeared, vanished)
}

type Appeared = Box<dyn Fn(gio::DBusConnection, &str, &str)>;
type Vanished = Box<dyn Fn(gio::DBusConnection, &str)>;

fn callbacks(f: impl Fn(Option<&str>) + 'static) -> (Appeared, Vanished) {
    let f = Rc::new(f);
    let on_vanished = f.clone();
    (Box::new(move |_, _, owner| f(Some(owner))), Box::new(move |_, _| on_vanished(None)))
}

impl Drop for NameWatch {
    fn drop(&mut self) {
        if let Some(connecting) = self.connecting.take() {
            connecting.abort();
        }
        if let Some(id) = self.id.take() {
            gio::bus_unwatch_name(id);
        }
    }
}

#[cfg(test)]
mod tests {
    use std::process::Command;

    use gtk::glib;

    use super::*;
    use crate::host::fake_bus::{FakeService, NAME, PrivateBus};
    use crate::testing::{connect, on_main_context, run_until, spin};

    #[test]
    fn reports_the_owner_then_none_and_stops_when_dropped() {
        on_main_context(|| {
            let context = glib::MainContext::default();
            let _owned = context.acquire().expect("the main context");
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let service_connection = connect(&bus);
            let service = FakeService::start(&service_connection).expect("the service");
            let seen = Rc::new(RefCell::new(Vec::new()));
            let log = seen.clone();
            let watch = NameWatch::new(&connect(&bus), NAME, move |owner| {
                log.borrow_mut().push(owner.map(str::to_owned));
            });
            service.own_name(true);
            let unique = service_connection.unique_name().map(|n| n.to_string());
            assert!(run_until(|| seen.borrow().last() == Some(&unique)), "the owner");
            service.own_name(false);
            assert!(run_until(|| seen.borrow().last() == Some(&None)), "no owner");
            drop(watch);
            let calls = seen.borrow().len();
            service.own_name(true);
            spin(50);
            assert_eq!(seen.borrow().len(), calls, "nothing after the drop");
        });
    }

    // The bus is per process, so the watch runs in a child test with the system bus pointing
    // nowhere; before #253 it aborted.
    #[test]
    fn a_bus_that_cannot_be_reached_has_no_owner() {
        let test = "dbus::name_watch::tests::reports_none_without_a_system_bus";
        let status = Command::new(std::env::current_exe().expect("the test binary"))
            .args(["--exact", test, "--ignored", "--test-threads=1"])
            .env("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent/lunebar-test-bus")
            .status()
            .expect("the child test runs");
        assert!(status.success(), "the child test: {status}");
    }

    #[test]
    #[ignore = "run by a_bus_that_cannot_be_reached_has_no_owner"]
    fn reports_none_without_a_system_bus() {
        on_main_context(|| {
            let seen = Rc::new(RefCell::new(Vec::new()));
            let log = seen.clone();
            let _watch = NameWatch::on_bus(gio::BusType::System, NAME, move |owner| {
                log.borrow_mut().push(owner.map(str::to_owned));
            });
            assert!(run_until(|| !seen.borrow().is_empty()), "a report");
            assert_eq!(*seen.borrow(), [None]);
        });
    }

    #[test]
    fn nothing_is_reported_when_dropped_while_connecting() {
        on_main_context(|| {
            let calls = Rc::new(RefCell::new(0));
            let count = calls.clone();
            let watch = NameWatch::on_bus(gio::BusType::System, NAME, move |_| {
                *count.borrow_mut() += 1;
            });
            let id = Rc::downgrade(&watch.id);
            drop(watch);
            spin(50);
            assert_eq!(*calls.borrow(), 0);
            assert!(id.upgrade().is_none(), "the watch is freed");
        });
    }
}
