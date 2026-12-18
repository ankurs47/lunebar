use std::cell::{Cell, RefCell};

use gtk::gio::prelude::*;

use super::*;
use crate::fakes::bus::{FakeService, NAME, PATH, PrivateBus};
use crate::testing::{connect, on_main_context, run_until, spin};

/// A set on `bus` that counts its changes, and the count.
fn counted(bus: &PrivateBus) -> (Rc<ProxySet>, Rc<Cell<usize>>) {
    let changes = Rc::new(Cell::new(0));
    let count = changes.clone();
    let on_change = Rc::new(move || count.set(count.get() + 1));
    (ProxySet::new(Bus::Given(connect(bus)), NAME, NAME, on_change), changes)
}

fn paths(list: &[&str]) -> BTreeSet<String> {
    list.iter().map(|p| (*p).to_owned()).collect()
}

#[test]
fn follows_the_wanted_objects_and_their_changes() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let service = FakeService::start(&connect(&bus)).expect("the service");
        service.own_name(true);
        let (set, changes) = counted(&bus);
        set.sync(&paths(&[PATH]));
        assert!(!set.settled(), "being made");
        assert!(run_until(|| set.settled() && changes.get() == 1), "made");
        assert_eq!(set.paths(), paths(&[PATH]));
        assert_eq!(set.props()[PATH].get("Count").and_then(|v| v.get::<u32>()), Some(0));

        service.set_count(4);
        assert!(run_until(|| set.props()[PATH].get("Count").and_then(|v| v.get()) == Some(4u32)));
        assert!(changes.get() >= 2, "the change was reported");

        let proxy = set.get(PATH).expect("the proxy").downgrade();
        set.sync(&BTreeSet::new());
        assert!(set.paths().is_empty());
        assert!(proxy.upgrade().is_none(), "the proxy is freed");
    });
}

#[test]
fn a_new_proxy_is_hooked_before_the_change() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let seen = Rc::new(RefCell::new(Vec::new()));
        let (hooked, changed) = (seen.clone(), seen.clone());
        let on_new: Hook = Rc::new(move |path, _| hooked.borrow_mut().push(format!("new {path}")));
        let on_change = Rc::new(move || changed.borrow_mut().push("change".to_owned()));
        let given = Bus::Given(connect(&bus));
        let set = ProxySet::with_hook(given, NAME, NAME, on_change, Some(on_new));
        set.sync(&paths(&[PATH]));
        assert!(run_until(|| set.settled()));
        assert_eq!(*seen.borrow(), [format!("new {PATH}"), "change".to_owned()]);
    });
}

// Whoever waits for the set to settle hears of it when a proxy can't be made. The bus is per
// process, so the set runs in a child test with the system bus pointing nowhere.
#[test]
fn a_proxy_that_cannot_be_made_settles_the_set_with_a_change() {
    let test = "dbus::proxy_set::tests::reports_a_proxy_without_a_system_bus";
    let status = std::process::Command::new(std::env::current_exe().expect("the test binary"))
        .args(["--exact", test, "--ignored", "--test-threads=1"])
        .env("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent/lunebar-test-bus")
        .status()
        .expect("the child test runs");
    assert!(status.success(), "the child test: {status}");
}

#[test]
#[ignore = "run by a_proxy_that_cannot_be_made_settles_the_set_with_a_change"]
fn reports_a_proxy_without_a_system_bus() {
    on_main_context(|| {
        let changes = Rc::new(Cell::new(0));
        let count = changes.clone();
        let on_change = Rc::new(move || count.set(count.get() + 1));
        let set = ProxySet::new(Bus::System, NAME, NAME, on_change);
        set.sync(&paths(&[PATH]));
        assert!(run_until(|| set.settled()), "settled");
        assert_eq!((changes.get(), set.paths().len()), (1, 0));
    });
}

#[test]
fn proxies_being_made_are_abandoned_when_unwanted_cleared_or_dropped() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let (set, changes) = counted(&bus);
        set.sync(&paths(&["/a", "/b"]));
        set.sync(&paths(&["/b"]));
        set.clear();
        assert!(set.settled());
        set.sync(&paths(&["/c"]));
        let weak = Rc::downgrade(&set);
        drop(set);
        spin(50);
        assert_eq!(changes.get(), 0, "nothing arrived");
        assert!(weak.upgrade().is_none(), "the set is freed");
    });
}
