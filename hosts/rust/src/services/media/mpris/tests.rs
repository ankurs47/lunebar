// The MPRIS backend against scripted players on a private bus: a player appearing with its
// properties, changing, being asked something, and going.
use gtk::glib::{self, prelude::*};

use super::super::Command;
use super::player::PATH;
use super::*;
use crate::fakes::object::FakeObject;
use crate::platform::dbus::NameOwner;
use crate::testing::{PrivateBus, connect, on_main_context, run_until};

const NAME: &str = "org.mpris.MediaPlayer2.test";

const ROOT_XML: &str = r#"<node><interface name="org.mpris.MediaPlayer2">
  <method name="Raise"/>
  <property name="Identity" type="s" access="read"/>
  <property name="DesktopEntry" type="s" access="read"/>
  <property name="CanRaise" type="b" access="read"/>
</interface></node>"#;

const PLAYER_XML: &str = r#"<node><interface name="org.mpris.MediaPlayer2.Player">
  <method name="Play"/><method name="Pause"/><method name="PlayPause"/><method name="Stop"/>
  <method name="Next"/><method name="Previous"/>
  <property name="PlaybackStatus" type="s" access="read"/>
  <property name="Metadata" type="a{sv}" access="read"/>
  <property name="Position" type="x" access="read"/>
  <property name="Volume" type="d" access="readwrite"/>
  <property name="Rate" type="d" access="read"/>
  <property name="Shuffle" type="b" access="readwrite"/>
  <property name="LoopStatus" type="s" access="readwrite"/>
  <property name="CanPlay" type="b" access="read"/>
  <property name="CanPause" type="b" access="read"/>
  <property name="CanGoNext" type="b" access="read"/>
  <property name="CanGoPrevious" type="b" access="read"/>
  <property name="CanSeek" type="b" access="read"/>
</interface></node>"#;

fn script(object: &FakeObject, properties: &[(&str, &str)]) {
    for (name, text) in properties {
        object.set_property(name, text, false).expect("a property");
    }
}

#[test]
fn a_player_appears_changes_is_asked_and_goes() {
    on_main_context(|| {
        let context = glib::MainContext::default();
        let _owned = context.acquire().expect("the main context");
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let (client, server) = (connect(&bus), connect(&bus));
        let root = FakeObject::start(&server, PATH, ROOT_XML).expect("the root");
        script(&root, &[("Identity", "'Test'"), ("DesktopEntry", "'test'"), ("CanRaise", "true")]);
        let player = FakeObject::start(&server, PATH, PLAYER_XML).expect("the player");
        script(
            &player,
            &[
                ("PlaybackStatus", "'Paused'"),
                ("Metadata", "{'xesam:title': <'Song'>, 'mpris:length': <int64 200000000>}"),
                ("Position", "int64 5000000"),
                ("Volume", "0.5"),
                ("Rate", "1.0"),
                ("Shuffle", "false"),
                ("LoopStatus", "'None'"),
                ("CanPlay", "true"),
                ("CanPause", "true"),
                ("CanGoNext", "true"),
                ("CanGoPrevious", "false"),
                ("CanSeek", "true"),
            ],
        );
        let mpris = Mpris::new(Bus::Given(client));
        mpris.follow(Follow { players: true, position: true });
        let owner = NameOwner::new(&server, NAME, |_| {});
        assert!(run_until(|| mpris.snapshot().players.len() == 1), "the player is listed");
        let snapshot = mpris.snapshot();
        let first = &snapshot.players[0];
        assert!(snapshot.available);
        assert_eq!(
            (first.name.as_str(), first.status, first.title.as_deref()),
            ("Test", "paused", Some("Song"))
        );
        assert_eq!((first.length, first.volume, first.can.raise), (Some(200.0), Some(50.0), true));
        assert_eq!(snapshot.current.as_deref(), Some(NAME));
        assert!(
            run_until(|| mpris.snapshot().players[0].position.is_some()),
            "the position is read"
        );
        assert_eq!(mpris.snapshot().players[0].position.map(|p| p.seconds), Some(5.0));

        script(&player, &[("PlaybackStatus", "'Playing'")]);
        assert!(run_until(|| mpris.snapshot().players[0].status == "playing"), "a change arrives");

        let pause = mpris.send(Request::Command(NAME.into(), Command::Pause));
        glib::spawn_future_local(async move { assert_eq!(pause.await, Ok(())) });
        assert!(run_until(|| player.calls().iter().any(|c| c.starts_with("Pause"))), "asked");

        let proxy = mpris.with_entry(NAME, |e| e.player_proxy()).expect("the player").downgrade();
        drop(owner);
        assert!(run_until(|| mpris.snapshot().players.is_empty()), "the player went");
        assert!(run_until(|| proxy.upgrade().is_none()), "its proxy is freed");
        mpris.follow(Follow::default());
        assert!(!mpris.following());
    });
}

#[test]
fn following_only_positions_still_connects() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let mpris = Mpris::new(Bus::Given(connect(&bus)));
        mpris.follow(Follow { players: false, position: true });
        assert!(run_until(|| mpris.snapshot().available), "it connected");
        mpris.follow(Follow::default());
        assert!(!mpris.following());
    });
}

#[test]
fn a_request_made_before_the_players_are_listed_waits_for_them() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let (client, server) = (connect(&bus), connect(&bus));
        let root = FakeObject::start(&server, PATH, ROOT_XML).expect("the root");
        script(&root, &[("Identity", "'Test'"), ("DesktopEntry", "'test'"), ("CanRaise", "true")]);
        let player = FakeObject::start(&server, PATH, PLAYER_XML).expect("the player");
        script(
            &player,
            &[("PlaybackStatus", "'Paused'"), ("Metadata", "{'xesam:title': <'Song'>}")],
        );
        let _owner = NameOwner::new(&server, NAME, |_| {});
        let mpris = Mpris::new(Bus::Given(client));
        mpris.follow(Follow { players: true, position: false });
        // Asked at once: the player isn't known yet, and the request waits for it.
        let asked = mpris.send(Request::Command(NAME.into(), Command::Pause));
        let result = Rc::new(RefCell::new(None));
        let slot = result.clone();
        glib::spawn_future_local(async move { *slot.borrow_mut() = Some(asked.await) });
        assert!(run_until(|| result.borrow().is_some()), "it was answered");
        assert_eq!(result.take(), Some(Ok(())));
        assert!(player.calls().iter().any(|c| c.starts_with("Pause")));
    });
}

#[test]
fn stopping_ends_the_session_and_fails_what_waited_at_its_gate() {
    on_main_context(|| {
        let Some(bus) = PrivateBus::start() else {
            println!("skipped: no dbus-daemon");
            return;
        };
        let mpris = Mpris::new(Bus::Given(connect(&bus)));
        mpris.follow(Follow { players: true, position: false });
        let waiting = mpris.send(Request::Command(NAME.into(), Command::Pause));
        mpris.follow(Follow::default());
        assert!(matches!(futures_util::FutureExt::now_or_never(waiting), Some(Err(_))));
        assert!(!mpris.following());
    });
}
