use std::cell::{Cell, RefCell};

use serde_json::json;

use super::*;
use crate::dbus::NameWatch;
use crate::host::dbus_objects::Objects;
use crate::host::fake_bus::{FakeService, MANAGER_PATH, NAME, PATH, PrivateBus};
use crate::testing::{connect, on_main_context, run_until};

/// A bus with the fake service on it, owning its name, and a client connection.
fn service() -> Option<(PrivateBus, FakeService, gio::DBusConnection)> {
    let bus = PrivateBus::start()?;
    let service = FakeService::start(&connect(&bus)).unwrap();
    let client = connect(&bus);
    let owned = Rc::new(Cell::new(false));
    let seen = owned.clone();
    let _watch = NameWatch::new(&client, NAME, move |o| seen.set(o.is_some()));
    service.own_name(true);
    assert!(run_until(|| owned.get()), "the name is owned");
    Some((bus, service, client))
}

fn address() -> Address {
    Address { name: NAME.into(), path: PATH.into(), iface: NAME.into() }
}

fn block_on<T>(future: impl Future<Output = T>) -> T {
    glib::MainContext::default().block_on(future)
}

type Seen = Rc<RefCell<Vec<Json>>>;

fn open(client: &gio::DBusConnection) -> (Proxy, Seen, Seen) {
    let (properties, signals): (Seen, Seen) = Default::default();
    let (p, s) = (properties.clone(), signals.clone());
    let proxy = block_on(Proxy::open(
        client.clone(),
        address(),
        move |all| p.borrow_mut().push(all),
        move |name, args| s.borrow_mut().push(json!([name, args])),
    ))
    .unwrap();
    (proxy, properties, signals)
}

#[test]
fn calls_with_plain_values_and_reads_properties() {
    on_main_context(|| {
        let Some((_bus, _service, client)) = service() else { return };
        let (proxy, _, _) = open(&client);
        assert_eq!(proxy.properties(), json!({ "Count": 0, "Name": "test" }));
        assert_eq!(
            block_on(proxy.call("Add".into(), vec![json!(2), json!(3)])).unwrap(),
            [json!(5)]
        );
        let pair = block_on(proxy.call("Pair".into(), vec![json!("abc")])).unwrap();
        assert_eq!(pair, [json!("abc"), json!(3)]);
    });
}

#[test]
fn bad_calls_fail_with_a_reason() {
    on_main_context(|| {
        let Some((_bus, _service, client)) = service() else { return };
        let (proxy, _, _) = open(&client);
        let error =
            |method: &str, args| block_on(proxy.call(method.into(), args)).unwrap_err().message;
        assert_eq!(error("Add", vec![json!(1)]), "Add: takes 2 arguments, not 1");
        assert_eq!(error("Add", vec![json!(1), json!("x")]), "Add: \"x\" doesn't fit D-Bus type i");
        assert_eq!(error("Nope", vec![]), "org.lunebar.Test has no method Nope");
        assert_eq!(error("Fail", vec![]), "it failed");
        let read_only = block_on(proxy.set("Name".into(), json!("x"))).unwrap_err();
        assert_eq!(read_only.message, "Name isn't a writable property");
    });
}

#[test]
fn a_set_and_a_signal_reach_the_callbacks() {
    on_main_context(|| {
        let Some((_bus, _service, client)) = service() else { return };
        let (proxy, properties, signals) = open(&client);
        block_on(proxy.set("Count".into(), json!(4))).unwrap();
        assert!(run_until(
            || properties.borrow().last() == Some(&json!({ "Count": 4, "Name": "test" }))
        ));
        block_on(proxy.call("Emit".into(), vec![json!("hi")])).unwrap();
        assert!(run_until(|| signals.borrow().last() == Some(&json!(["Ping", ["hi"]]))));
    });
}

#[test]
fn properties_go_with_the_owner_and_come_back_with_it() {
    on_main_context(|| {
        let Some((_bus, service, client)) = service() else { return };
        let (_proxy, properties, _) = open(&client);
        service.own_name(false);
        assert!(run_until(|| properties.borrow().last() == Some(&json!({}))));
        service.own_name(true);
        assert!(run_until(|| properties.borrow().last().is_some_and(|p| p["Name"] == "test")));
    });
}

#[test]
fn dropping_the_proxy_stops_its_callbacks() {
    on_main_context(|| {
        let Some((_bus, service, client)) = service() else { return };
        let (proxy, properties, _) = open(&client);
        drop(proxy);
        service.set_count(9);
        let ctx = glib::MainContext::default();
        for _ in 0..50 {
            ctx.iteration(false);
        }
        assert!(properties.borrow().is_empty());
    });
}

#[test]
fn objects_follow_the_tree() {
    on_main_context(|| {
        let Some((_bus, service, client)) = service() else { return };
        let trees: Seen = Seen::default();
        let seen = trees.clone();
        let objects = Objects::open(client, NAME.into(), MANAGER_PATH.into(), move |tree| {
            seen.borrow_mut().push(tree);
        });
        let objects = block_on(objects).unwrap();
        assert_eq!(objects.tree(), json!({ PATH: { NAME: { "Count": 0, "Name": "test" } } }));
        service.set_count(2);
        assert!(run_until(|| trees.borrow().last().is_some_and(|t| t[PATH][NAME]["Count"] == 2)));
    });
}

#[test]
fn a_tree_queued_when_objects_are_dropped_isnt_sent() {
    on_main_context(|| {
        let Some((_bus, service, client)) = service() else { return };
        let trees: Seen = Seen::default();
        let seen = trees.clone();
        let objects = Objects::open(client, NAME.into(), MANAGER_PATH.into(), move |tree| {
            seen.borrow_mut().push(tree);
        });
        let objects = block_on(objects).unwrap();
        let client = objects.client().clone();
        service.set_count(3);
        // Up to the change arriving, which queues the tree; the idle hasn't run yet.
        let changed = Rc::new(Cell::new(false));
        let seen_change = changed.clone();
        client.connect_local("interface-proxy-properties-changed", false, move |_| {
            seen_change.set(true);
            None
        });
        let ctx = glib::MainContext::default();
        while !changed.get() {
            ctx.iteration(true);
        }
        drop(objects);
        for _ in 0..50 {
            ctx.iteration(false);
        }
        assert!(trees.borrow().is_empty());
    });
}
