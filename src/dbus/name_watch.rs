// Following a bus name's owner, until dropped.
use std::rc::Rc;

use gtk::gio;

/// Calls its function with the name's owner (`None` without one): once when known, then on each
/// change.
pub struct NameWatch(Option<gio::WatcherId>);

impl NameWatch {
    pub fn new(
        connection: &gio::DBusConnection,
        name: &str,
        f: impl Fn(Option<&str>) + 'static,
    ) -> Self {
        let (appeared, vanished) = callbacks(f);
        let flags = gio::BusNameWatcherFlags::NONE;
        let id = gio::bus_watch_name_on_connection(connection, name, flags, appeared, vanished);
        Self(Some(id))
    }

    /// As `new`, on the `bus` connection GIO shares.
    pub fn on_bus(bus: gio::BusType, name: &str, f: impl Fn(Option<&str>) + 'static) -> Self {
        let (appeared, vanished) = callbacks(f);
        let id = gio::bus_watch_name(bus, name, gio::BusNameWatcherFlags::NONE, appeared, vanished);
        Self(Some(id))
    }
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
        if let Some(id) = self.0.take() {
            gio::bus_unwatch_name(id);
        }
    }
}

#[cfg(test)]
mod tests {
    use std::cell::RefCell;

    use gtk::glib;

    use super::*;
    use crate::host::fake_bus::{FakeService, NAME, PrivateBus};
    use crate::testing::{connect, on_main_context, run_until};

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
            for _ in 0..50 {
                context.iteration(false);
            }
            assert_eq!(seen.borrow().len(), calls, "nothing after the drop");
        });
    }
}
