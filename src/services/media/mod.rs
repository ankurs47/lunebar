// `svc.media` (services.md): the MPRIS players as a list, the current one, and its position. The
// `players` feed keeps the backend connected and is held for good: which player is current
// depends on what started playing since, which only a connection that stays up can see. The
// `position` feed makes the backend read positions; the service counts on from them, ticking on
// each whole second of the track while the current player plays. Controls are methods on the
// service (the current player) and on each player; volume, shuffle and repeat are writable
// fields of a player through a coalescing setter, and `position` of the service seeks.
mod values;
mod writes;

use std::cell::RefCell;
use std::rc::{Rc, Weak};
use std::time::{Duration, Instant};

use super::backed::Backed;
use super::feeds::{Feeds, Lease};
use super::published::Published;
use super::setter::{Sent, Setter, nothing_sent, sent_when_done};
use super::table::{Field, ItemField, ItemMethod, Kind, Table};
use super::{Service, id_arg};
use crate::engine::{HostError, Value};
use crate::guard::Timer;
use crate::media::{Backend, Command, Follow, Request, Snapshot};
use values::{position, values};
use writes::{Key, checked, current_value, request_of};

static TABLE: Table = Table {
    name: "media",
    fields: &[
        Field::new("available", Kind::Value).feed("players"),
        Field::new("players", Kind::List).feed("players"),
        Field::new("player", Kind::Item("players")).feed("players"),
        Field::new("position", Kind::Value).feed("position").writable(),
    ],
    methods: &["play", "pause", "play_pause", "stop", "next", "previous", "raise"],
    item_methods: &[
        ItemMethod { list: "players", name: "play", method: "play_player" },
        ItemMethod { list: "players", name: "pause", method: "pause_player" },
        ItemMethod { list: "players", name: "play_pause", method: "play_pause_player" },
        ItemMethod { list: "players", name: "stop", method: "stop_player" },
        ItemMethod { list: "players", name: "next", method: "next_player" },
        ItemMethod { list: "players", name: "previous", method: "previous_player" },
        ItemMethod { list: "players", name: "raise", method: "raise_player" },
    ],
    item_writes: &[
        ItemField { list: "players", name: "volume" },
        ItemField { list: "players", name: "shuffle" },
        ItemField { list: "players", name: "repeat" },
    ],
    ..Table::NONE
};

type Clock = Rc<dyn Fn() -> Instant>;

pub struct MediaService {
    backed: Rc<Backed<dyn Backend>>,
    setter: Rc<Setter<Key>>,
    clock: Rc<RefCell<Clock>>,
    ticker: Timer,
    /// The `players` feed, held for good.
    _always_on: Option<Lease>,
}

impl MediaService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let clock: Rc<RefCell<Clock>> = Rc::new(RefCell::new(Rc::new(Instant::now)));
        let now = clock.clone();
        let backed = Backed::new(&TABLE, backend, follow, move |s| values(s, (now.borrow())()));
        let service = Rc::new_cyclic(|weak: &Weak<Self>| Self {
            backed: backed.clone(),
            setter: Setter::new("media", sender(weak.clone())),
            clock,
            ticker: Timer::default(),
            _always_on: backed.feeds().acquire("players"),
        });
        let weak = Rc::downgrade(&service);
        backed.after_update(move || {
            if let Some(service) = weak.upgrade() {
                service.schedule_tick();
            }
        });
        service
    }

    /// Swaps the backend: tests fake the players with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        self.backed.use_backend(backend);
    }

    /// Counts time with `now`, for tests.
    pub fn use_clock(&self, now: impl Fn() -> Instant + 'static) {
        self.clock.replace(Rc::new(now));
    }

    // While the position is read and the current player plays, the next republish is due at the
    // next whole second of the track; otherwise nothing is.
    fn schedule_tick(&self) {
        match self.next_tick() {
            Some(delay) => {
                let weak = Rc::downgrade(&self.backed);
                self.ticker.once(delay, move || {
                    if let Some(backed) = weak.upgrade() {
                        backed.republish();
                    }
                });
            }
            None => self.ticker.stop(),
        }
    }

    fn next_tick(&self) -> Option<Duration> {
        if !self.backed.feeds().running("position") {
            return None;
        }
        let snapshot = self.backed.backend().snapshot();
        let player = snapshot.players.iter().find(|p| Some(&p.id) == snapshot.current.as_ref())?;
        let now = (self.clock.borrow())();
        let seconds = position(&snapshot, now).filter(|_| player.status == "playing")?;
        // At the end of the track there's nothing to count on to, whatever the player says.
        if player.length.is_some_and(|length| seconds >= length) {
            return None;
        }
        // A margin past the second, so the tick reads it rather than the one before.
        let wait = (1.0 - seconds.fract()) / player.rate + 0.02;
        Some(Duration::from_secs_f64(wait.clamp(0.05, 1.0)))
    }

    fn send(&self, request: Request, feed: &str) {
        self.backed.feeds().touch(feed);
        self.backed.backend().send(request, Box::new(|_| {}));
    }

    fn current_id(&self) -> Result<String, HostError> {
        current_of(&self.backed.backend().snapshot())
    }
}

fn current_of(snapshot: &Snapshot) -> Result<String, HostError> {
    snapshot.current.clone().ok_or_else(|| HostError::invalid("media: no player"))
}

fn follow(feeds: &Feeds) -> Follow {
    Follow { players: feeds.running("players"), position: feeds.running("position") }
}

// `play` → `Play`; `play_pause_player` → `PlayPause`, for the item method of that name.
fn command_of(method: &str) -> Option<(Command, bool)> {
    let (name, item) = match method.strip_suffix("_player") {
        Some(name) => (name, true),
        None => (method, false),
    };
    let command = match name {
        "play" => Command::Play,
        "pause" => Command::Pause,
        "play_pause" => Command::PlayPause,
        "stop" => Command::Stop,
        "next" => Command::Next,
        "previous" => Command::Previous,
        "raise" => Command::Raise,
        _ => return None,
    };
    Some((command, item))
}

impl Service for MediaService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(self.backed.feeds())
    }

    fn call(&self, method: &str, args: &[Value]) -> Result<Value, HostError> {
        let (command, item) = command_of(method)
            .ok_or_else(|| HostError::invalid(format!("media: no method '{method}'")))?;
        let id =
            if item { id_arg("media", method, args, 0)?.to_owned() } else { self.current_id()? };
        self.send(Request::Command(id, command), "players");
        Ok(Value::Null)
    }

    fn write(
        &self,
        list: Option<&str>,
        id: &Value,
        field: &str,
        value: &Value,
    ) -> Result<(), HostError> {
        let snapshot = self.backed.backend().snapshot();
        let key = writes::key_of(list, id, field, current_of(&snapshot))?;
        let value = checked(&key, value).ok_or_else(|| {
            HostError::invalid(format!("media: {field}: {}", writes::expected(&key)))
        })?;
        self.backed.feeds().touch(if matches!(key, Key::Position(_)) {
            "position"
        } else {
            "players"
        });
        let current = current_value(&snapshot, &key, (self.clock.borrow())());
        self.setter.write(key, value, &current);
        Ok(())
    }
}

// The setter's sender: each coalesced write becomes one request to the current backend.
fn sender(weak: Weak<MediaService>) -> impl Fn(&Key, &Value) -> Sent {
    move |key, value| {
        let Some(service) = weak.upgrade() else { return nothing_sent() };
        let request = request_of(key, value, &service.backed.backend().snapshot());
        let Some(request) = request else { return nothing_sent() };
        // The backend logs why a player refused, so the setter has nothing to add.
        let sent = sent_when_done(|done| service.backed.backend().send(request, done));
        Box::pin(async move {
            let _ = sent.await;
            Ok(())
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::media::fake::Fake;
    use crate::media::{Player, Position, Snapshot};
    use crate::testing::on_main_context;
    use crate::testing::typedefs::assert_typedefs_match;

    fn player(id: &str, status: &'static str) -> Player {
        Player {
            id: id.into(),
            name: id.to_uppercase(),
            status,
            title: Some(format!("{id} song")),
            ..Player::default()
        }
    }

    fn snapshot(at: Instant) -> Snapshot {
        let playing = Player {
            length: Some(200.0),
            volume: Some(40.0),
            shuffle: Some(false),
            position: Some(Position { seconds: 30.0, at }),
            ..player("a", "playing")
        };
        Snapshot {
            available: true,
            players: vec![playing, player("b", "paused")],
            current: Some("a".into()),
        }
    }

    fn faked() -> (Rc<MediaService>, Rc<Fake>, Instant) {
        let fake = Rc::new(Fake::default());
        let service = MediaService::new(fake.clone());
        service.backed.feeds().set_linger(Duration::ZERO);
        let start = Instant::now();
        service.use_clock(move || start + Duration::from_secs(4));
        fake.set(snapshot(start));
        (service, fake, start)
    }

    fn value(service: &MediaService, field: &str) -> Value {
        service.backed.published().values().get(field).clone()
    }

    #[test]
    fn players_and_the_current_one_are_published() {
        on_main_context(|| {
            let (service, _, _) = faked();
            assert_eq!(value(&service, "player"), Value::from("a"));
            let Value::Array(players) = value(&service, "players") else { panic!("a list") };
            assert_eq!(players.len(), 2);
            assert_eq!(*players[0].get("status"), Value::from("playing"));
            assert_eq!(*players[0].get("artist"), Value::Null);
            assert_eq!(*players[0].get("length"), Value::from(200.0));
        });
    }

    #[test]
    fn the_players_feed_is_held_and_the_position_feed_follows_its_readers() {
        on_main_context(|| {
            let (service, fake, _) = faked();
            assert_eq!(fake.following(), Follow { players: true, position: false });
            let lease = service.backed.feeds().acquire("position");
            assert_eq!(fake.following(), Follow { players: true, position: true });
            drop(lease);
            assert!(!fake.following().position);
        });
    }

    #[test]
    fn the_position_counts_on_from_the_reading_while_playing() {
        on_main_context(|| {
            let (service, _, _) = faked();
            assert_eq!(value(&service, "position"), Value::from(34.0));
        });
    }

    #[test]
    fn commands_go_to_the_current_player_or_the_one_named() {
        on_main_context(|| {
            let (service, fake, _) = faked();
            service.call("pause", &[]).expect("pause");
            service.call("next_player", &["b".into()]).expect("next");
            assert_eq!(
                fake.take_requests(),
                [
                    Request::Command("a".into(), Command::Pause),
                    Request::Command("b".into(), Command::Next)
                ]
            );
            let e = service.call("play_player", &[]).expect_err("an id is needed");
            assert_eq!(e.message, "media: play_player: argument 1 must be an id");
            fake.set(Snapshot::default());
            let e = service.call("play", &[]).expect_err("no player");
            assert_eq!(e.message, "media: no player");
        });
    }

    #[test]
    fn writes_are_checked_and_reach_the_player() {
        on_main_context(|| {
            let (service, fake, _) = faked();
            service.write(Some("players"), &"a".into(), "volume", &70.0.into()).expect("volume");
            service.write(Some("players"), &"a".into(), "repeat", &"track".into()).expect("repeat");
            service.write(None, &Value::Null, "position", &90.0.into()).expect("seek");
            assert_eq!(
                fake.take_requests(),
                [
                    Request::Volume("a".into(), 70.0),
                    Request::Repeat("a".into(), "track"),
                    Request::Position("a".into(), 90.0)
                ]
            );
            let bad = service.write(Some("players"), &"a".into(), "repeat", &"twice".into());
            assert!(bad.expect_err("not a mode").message.contains("none, track or playlist"));
            assert!(service.write(Some("players"), &"a".into(), "title", &"x".into()).is_err());
        });
    }

    #[test]
    fn a_tick_is_due_on_the_next_whole_second_and_never_at_the_end_of_the_track() {
        on_main_context(|| {
            let (service, fake, start) = faked();
            assert_eq!(service.next_tick(), None, "positions aren't followed");
            let _lease = service.backed.feeds().acquire("position");
            assert_eq!(service.next_tick(), Some(Duration::from_secs(1)));
            let mut ended = snapshot(start);
            ended.players[0].length = Some(34.0);
            fake.set(ended);
            assert_eq!(service.next_tick(), None, "nothing to count on to");
            let mut paused = snapshot(start);
            paused.players[0].status = "paused";
            fake.set(paused);
            assert_eq!(service.next_tick(), None, "not playing");
        });
    }

    #[test]
    fn a_seek_is_written_to_the_player_that_was_current() {
        on_main_context(|| {
            let (service, fake, _) = faked();
            service.write(None, &Value::Null, "position", &90.0.into()).expect("seek");
            assert_eq!(fake.take_requests(), [Request::Position("a".into(), 90.0)]);
            fake.set(Snapshot::default());
            let e = service.write(None, &Value::Null, "position", &90.0.into()).expect_err("none");
            assert_eq!(e.message, "media: no player");
        });
    }

    #[test]
    fn the_service_is_freed() {
        on_main_context(|| {
            let (service, fake, _) = faked();
            let _lease = service.backed.feeds().acquire("position");
            let weak = Rc::downgrade(&service);
            drop(_lease);
            drop(service);
            assert!(weak.upgrade().is_none());
            fake.set(Snapshot::default());
        });
    }

    #[test]
    fn the_svc_js_typedefs_name_what_it_publishes() {
        let (service, _, _) = faked();
        assert_typedefs_match(service.backed.published());
    }
}
