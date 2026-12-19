// The locator against a fake GeoClue on a private bus and a time zone of the test's own.
use std::cell::Cell;
use std::path::Path;
use std::sync::Mutex;

use super::*;
use crate::testing::geoclue::{Answer, FakeGeoClue};
use crate::testing::{PrivateBus, TempDir, connect, on_main_context, run_until, spin, temp_dir};

const TABLE: &str = "DE\t+5230+01322\tEurope/Berlin\nJP\t+353916+1394441\tAsia/Tokyo\n";

struct Setup {
    // Dropped in this order: the locator's client, then the fake, then the bus.
    locator: Rc<Locator>,
    notified: Rc<Cell<u32>>,
    zone: Arc<Mutex<String>>,
    dir: TempDir,
    geoclue: Option<FakeGeoClue>,
    _bus: PrivateBus,
}

/// `None` (the test skips) without `dbus-daemon`.
fn setup(answer: Option<Answer>, timeout: Duration) -> Option<Setup> {
    let Some(bus) = PrivateBus::start() else {
        println!("skipped: no dbus-daemon");
        return None;
    };
    let geoclue = answer.map(|a| FakeGeoClue::start(&connect(&bus), a));
    let dir = temp_dir();
    std::fs::write(dir.path().join("zone1970.tab"), TABLE).expect("written");
    std::os::unix::fs::symlink("zoneinfo/Europe/Berlin", dir.path().join("localtime")).expect("ln");
    let zone = Arc::new(Mutex::new("Europe/Berlin".to_owned()));
    let read = zone.clone();
    let locator = Locator::new(Settings {
        bus: Bus::Given(connect(&bus)),
        zone: Arc::new(move || Some(read.lock().ok()?.clone())),
        tzdata: dir.path().into(),
        localtime: dir.path().join("localtime"),
        timeout,
    });
    let notified = Rc::new(Cell::new(0));
    let counted = notified.clone();
    locator.listen(Rc::new(move || counted.set(counted.get() + 1)));
    Some(Setup { locator, notified, zone, dir, geoclue, _bus: bus })
}

const LONG: Duration = Duration::from_secs(60);

fn origin(s: &Setup) -> Option<Origin> {
    s.locator.snapshot().map(|f| f.origin)
}

fn latitude(s: &Setup) -> Option<f64> {
    s.locator.snapshot().map(|f| f.latitude)
}

#[test]
fn a_geoclue_fix_is_published_and_followed_and_stopping_stops_the_client() {
    on_main_context(|| {
        let Some(s) = setup(Some(Answer::Fix(48.1, 11.6, 3000.0)), LONG) else { return };
        let geoclue = s.geoclue.as_ref().expect("a fake GeoClue");
        s.locator.follow(true);
        assert!(run_until(|| s.notified.get() > 0), "a fix came");
        let fix = s.locator.snapshot().expect("a fix");
        assert_eq!((fix.latitude, fix.longitude, fix.accuracy), (48.1, 11.6, Some(3000.0)));
        assert_eq!(fix.origin, Origin::GeoClue);
        assert_eq!((geoclue.desktop_id().as_str(), geoclue.accuracy_level()), ("lunebar", 4));
        assert_eq!(geoclue.distance_threshold(), 1000, "small drifts aren't moves");
        geoclue.move_to(35.0, 139.0, 500.0);
        assert!(run_until(|| latitude(&s) == Some(35.0)), "the move was followed");
        s.locator.follow(false);
        assert!(run_until(|| geoclue.stops() == 1), "the client was stopped");
        assert_eq!(latitude(&s), Some(35.0), "stopped keeps the last fix");
    });
}

#[test]
fn a_refusal_falls_back_to_the_time_zone_at_once() {
    on_main_context(|| {
        let Some(s) = setup(Some(Answer::Refuse), LONG) else { return };
        s.locator.follow(true);
        assert!(run_until(|| s.notified.get() > 0), "the time zone answered");
        let fix = s.locator.snapshot().expect("Berlin");
        assert_eq!((fix.latitude, fix.accuracy, fix.origin), (52.5, None, Origin::TimeZone));
    });
}

#[test]
fn without_geoclue_the_time_zone_answers() {
    on_main_context(|| {
        let Some(s) = setup(None, LONG) else { return };
        s.locator.follow(true);
        assert!(run_until(|| s.notified.get() > 0), "the time zone answered");
        assert_eq!(origin(&s), Some(Origin::TimeZone));
    });
}

#[test]
fn a_silent_geoclue_is_waited_for_until_the_timeout() {
    on_main_context(|| {
        let Some(s) = setup(Some(Answer::Silent), Duration::from_millis(300)) else { return };
        s.locator.follow(true);
        spin(50);
        assert_eq!(s.notified.get(), 0, "pending while GeoClue may still answer");
        assert!(run_until(|| s.notified.get() > 0), "the time zone answered after the timeout");
        assert_eq!(origin(&s), Some(Origin::TimeZone));
    });
}

#[test]
fn a_new_time_zone_moves_the_fallback_and_one_without_a_city_is_no_location() {
    on_main_context(|| {
        let Some(s) = setup(Some(Answer::Refuse), LONG) else { return };
        s.locator.follow(true);
        assert!(run_until(|| latitude(&s) == Some(52.5)), "Berlin");
        set_zone(&s, "Asia/Tokyo");
        assert!(run_until(|| latitude(&s).is_some_and(|l| (l - 35.654_4).abs() < 1e-3)), "Tokyo");
        set_zone(&s, "UTC");
        assert!(run_until(|| s.locator.snapshot().is_none()), "UTC has no city");
    });
}

#[test]
fn stopping_while_the_client_is_made_never_starts_it_and_the_locator_is_freed() {
    on_main_context(|| {
        let Some(s) = setup(Some(Answer::Fix(1.0, 2.0, 10.0)), LONG) else { return };
        s.locator.follow(true);
        s.locator.follow(false);
        let geoclue = s.geoclue.as_ref().expect("a fake GeoClue");
        // Long enough for GetClient, the properties and Start, had they gone on.
        spin(200);
        assert_eq!(geoclue.starts(), 0, "not started after the feed stopped");
        assert!(!geoclue.active());
        assert_eq!(s.notified.get(), 0, "nothing from the old start");
        let weak = Rc::downgrade(&s.locator);
        let Setup { locator, .. } = s;
        drop(locator);
        assert!(weak.upgrade().is_none());
    });
}

#[test]
fn stopping_during_start_stops_the_client_at_once() {
    on_main_context(|| {
        let Some(s) = setup(Some(Answer::Silent), LONG) else { return };
        let geoclue = s.geoclue.as_ref().expect("a fake GeoClue");
        s.locator.follow(true);
        assert!(run_until(|| geoclue.starts() == 1), "Start is in flight");
        let stopped = std::time::Instant::now();
        s.locator.follow(false);
        assert!(run_until(|| geoclue.stops() == 1), "the client was stopped");
        assert!(stopped.elapsed() < Duration::from_secs(1), "not after Start timed out");
    });
}

#[test]
fn a_start_geoclue_completes_after_the_stop_is_stopped_again() {
    on_main_context(|| {
        let Some(s) = setup(Some(Answer::Silent), LONG) else { return };
        let geoclue = s.geoclue.as_ref().expect("a fake GeoClue");
        s.locator.follow(true);
        assert!(run_until(|| geoclue.starts() == 1), "Start is in flight");
        s.locator.follow(false);
        assert!(run_until(|| geoclue.stops() == 1), "stopped at once");
        geoclue.start_held();
        assert!(run_until(|| geoclue.stops() == 2), "stopped again once Start finished");
        assert!(!geoclue.active());
        assert_eq!(s.notified.get(), 0);
    });
}

// As timedatectl does: the name changes, then `/etc/localtime` is replaced.
fn set_zone(s: &Setup, zone: &str) {
    *s.zone.lock().expect("the zone") = zone.to_owned();
    let new = s.dir.path().join("localtime.new");
    std::os::unix::fs::symlink(Path::new("zoneinfo").join(zone), &new).expect("ln");
    std::fs::rename(new, s.dir.path().join("localtime")).expect("renamed");
}

#[test]
fn reading_the_same_zone_again_tells_nobody() {
    on_main_context(|| {
        let Some(s) = setup(None, LONG) else { return };
        s.locator.follow(true);
        assert!(run_until(|| s.notified.get() == 1), "Berlin");
        set_zone(&s, "Europe/Berlin");
        spin(200);
        assert_eq!(s.notified.get(), 1, "the same city was not told again");
        set_zone(&s, "Asia/Tokyo");
        assert!(run_until(|| s.notified.get() == 2), "a different one is");
    });
}
