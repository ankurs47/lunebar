// The backend against a fake BlueZ on a private bus.
use std::cell::Cell;

use glib::variant::ToVariant;

use super::*;
use crate::bluetooth::Device;
use crate::testing::bluez::{ADAPTER, FakeBluez};
use crate::testing::{PrivateBus, block_on, connect, on_main_context, run_until};

const PODS: &str = "00:11:22:33:44:55";
const DEVICE1: &str = "org.bluez.Device1";

struct Setup {
    // Dropped in this order: the backend's client, then the fake, then the bus.
    bluez: Rc<Bluez>,
    notified: Rc<Cell<u32>>,
    fake: FakeBluez,
    _bus: PrivateBus,
}

/// `None` (the test skips) without `dbus-daemon`.
fn setup() -> Option<Setup> {
    let Some(bus) = PrivateBus::start() else {
        println!("skipped: no dbus-daemon");
        return None;
    };
    let fake = FakeBluez::start(&connect(&bus));
    let bluez = Bluez::new(Bus::Given(connect(&bus)));
    let notified = Rc::new(Cell::new(0));
    let counted = notified.clone();
    bluez.listen(Rc::new(move || counted.set(counted.get() + 1)));
    Some(Setup { bluez, notified, fake, _bus: bus })
}

const DEVICES: Follow = Follow { devices: true, discovery: false };
const DISCOVERY: Follow = Follow { devices: true, discovery: true };

fn device(s: &Setup, id: &str) -> Option<Device> {
    s.bluez.snapshot().devices.into_iter().find(|d| d.id == id)
}

#[test]
fn the_adapter_and_its_devices_are_followed_and_stopping_keeps_them() {
    on_main_context(|| {
        let Some(s) = setup() else { return };
        let pods = s.fake.add_device(PODS, Some("Pods"), true);
        s.fake.add_battery(&pods, 70);
        s.bluez.follow(DEVICES);
        assert!(run_until(|| s.bluez.snapshot().available), "the adapter was listed");
        let listed = device(&s, PODS).expect("the device");
        assert_eq!((listed.name.as_str(), listed.battery), ("Pods", Some(70.0)));
        s.fake.set(&pods, DEVICE1, "Connected", true.to_variant());
        assert!(run_until(|| device(&s, PODS).is_some_and(|d| d.connected)), "a change followed");
        s.fake.add_device("00:00:00:00:00:02", None, false);
        s.fake.add_device("00:00:00:00:00:03", Some("Speaker"), false);
        assert!(run_until(|| s.bluez.snapshot().devices.len() == 2), "a named find listed, alone");
        s.bluez.follow(Follow::default());
        let before = s.notified.get();
        s.fake.set(&pods, DEVICE1, "Connected", false.to_variant());
        crate::testing::spin(20);
        assert_eq!(s.notified.get(), before, "stopped, nothing more");
        assert!(device(&s, PODS).is_some_and(|d| d.connected), "the last values stay");
    });
}

#[test]
fn without_bluez_it_is_unavailable_once_connected_not_before() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else { return };
        let bluez = Bluez::new(Bus::Given(connect(&bus)));
        let notified = Rc::new(Cell::new(0));
        let counted = notified.clone();
        bluez.listen(Rc::new(move || counted.set(counted.get() + 1)));
        bluez.follow(DEVICES);
        assert!(run_until(|| notified.get() > 0), "a snapshot came");
        assert!(!bluez.snapshot().available);
        let e = block_on(bluez.send(Request::SetPowered(true))).expect_err("no adapter");
        assert_eq!(e, "no Bluetooth adapter");
    });
}

#[test]
fn discovery_runs_while_held_and_powered() {
    on_main_context(|| {
        let Some(s) = setup() else { return };
        let starts = || s.fake.calls().iter().filter(|c| c.starts_with("StartDiscovery")).count();
        let stops = || s.fake.calls().iter().filter(|c| c.starts_with("StopDiscovery")).count();
        s.bluez.follow(DISCOVERY);
        assert!(run_until(|| s.bluez.snapshot().discovering), "scanning");
        block_on(s.bluez.send(Request::SetPowered(false))).expect("powered off");
        assert!(run_until(|| !s.bluez.snapshot().discovering), "powering off ends it");
        block_on(s.bluez.send(Request::SetPowered(true))).expect("powered on");
        assert!(run_until(|| s.bluez.snapshot().discovering), "powering on starts it again");
        assert_eq!((starts(), stops()), (2, 0), "BlueZ ended the first itself");
        s.bluez.follow(DEVICES);
        assert!(run_until(|| stops() == 1), "let go, it ends");
        s.bluez.follow(DISCOVERY);
        assert!(run_until(|| starts() == 3));
        s.bluez.follow(Follow::default());
        assert!(run_until(|| stops() == 2), "stopping ends it too");
    });
}

#[test]
fn a_failed_start_of_discovery_is_tried_again_on_the_next_change() {
    on_main_context(|| {
        let Some(s) = setup() else { return };
        s.fake.fail("StartDiscovery", "Not Ready");
        let pods = s.fake.add_device(PODS, Some("Pods"), true);
        s.bluez.follow(DISCOVERY);
        assert!(run_until(|| s.fake.calls().len() == 1), "tried");
        let forgotten = || s.bluez.discovering_on.borrow().is_none();
        assert!(run_until(forgotten), "forgotten once it failed");
        crate::testing::spin(20);
        assert_eq!(s.fake.calls().len(), 1, "not tried again until something changes");
        s.fake.set(&pods, DEVICE1, "Connected", true.to_variant());
        assert!(run_until(|| s.fake.calls().len() == 2), "tried again");
    });
}

#[test]
fn a_device_is_busy_while_connecting_and_failures_say_why() {
    on_main_context(|| {
        let Some(s) = setup() else { return };
        let pods = s.fake.add_device(PODS, Some("Pods"), false);
        s.bluez.follow(DEVICES);
        assert!(run_until(|| device(&s, PODS).is_some()));
        s.fake.hold("Connect");
        let answered = Rc::new(Cell::new(0));
        for _ in 0..2 {
            let (connect, answered) =
                (s.bluez.send(Request::Connect(PODS.into())), answered.clone());
            glib::spawn_future_local(async move {
                connect.await.expect("connected");
                answered.set(answered.get() + 1);
            });
        }
        let busy = || device(&s, PODS).is_some_and(|d| d.busy);
        assert!(run_until(|| s.fake.calls().len() == 2 && busy()), "both sent, and busy");
        s.fake.release();
        assert!(run_until(|| answered.get() == 1), "the first answered");
        crate::testing::spin(20);
        assert!(busy(), "busy while the second is in flight");
        s.fake.release();
        assert!(run_until(|| answered.get() == 2), "both answered");
        assert!(run_until(|| device(&s, PODS).is_some_and(|d| d.connected && !d.busy)));
        s.fake.fail("Pair", "Authentication Failed");
        let e = block_on(s.bluez.send(Request::Pair(PODS.into()))).expect_err("refused");
        assert_eq!(e, "Authentication Failed");
        assert!(run_until(|| device(&s, PODS).is_some_and(|d| !d.busy)), "not left busy");
        let e = block_on(s.bluez.send(Request::Connect("nope".into()))).expect_err("unknown");
        assert_eq!(e, "no such device");
        assert!(s.fake.property(&pods, DEVICE1, "Paired").is_some());
    });
}

#[test]
fn pairing_trusts_and_forgetting_removes() {
    on_main_context(|| {
        let Some(s) = setup() else { return };
        s.fake.add_device(PODS, Some("Pods"), false);
        s.bluez.follow(DEVICES);
        block_on(s.bluez.send(Request::Pair(PODS.into()))).expect("paired");
        assert!(run_until(|| device(&s, PODS).is_some_and(|d| d.paired && d.trusted)));
        block_on(s.bluez.send(Request::SetTrusted(PODS.into(), false))).expect("untrusted");
        assert!(run_until(|| device(&s, PODS).is_some_and(|d| !d.trusted)));
        block_on(s.bluez.send(Request::Forget(PODS.into()))).expect("forgotten");
        assert!(run_until(|| device(&s, PODS).is_none()), "gone");
        assert!(s.fake.calls().contains(&format!("RemoveDevice {ADAPTER}")));
        assert!(s.fake.owned());
    });
}

#[test]
fn a_followed_backend_is_freed_when_dropped() {
    on_main_context(|| {
        let Some(s) = setup() else { return };
        s.bluez.follow(DISCOVERY);
        assert!(run_until(|| s.bluez.snapshot().discovering));
        let weak = Rc::downgrade(&s.bluez);
        drop(s.bluez);
        crate::testing::spin(20);
        assert!(weak.upgrade().is_none(), "no cycle holds it");
    });
}
