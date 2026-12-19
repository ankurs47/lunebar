// One player's two proxies, and what listens to them.
use std::rc::Weak;
use std::time::Instant;

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::Mpris;
use crate::dbus::{self, Bus, Object, WatchedProxy};
use crate::media::{Player, Position, convert};

pub const PATH: &str = "/org/mpris/MediaPlayer2";
pub const ROOT: &str = "org.mpris.MediaPlayer2";
pub const PLAYER: &str = "org.mpris.MediaPlayer2.Player";

/// Changes after which the position read earlier no longer holds.
const MOVES: &[&str] = &["PlaybackStatus", "Metadata", "Rate"];

pub struct Entry {
    root: WatchedProxy,
    player: WatchedProxy,
    /// Read while positions are followed.
    pub position: Option<Position>,
    /// How fast `position` was counting on when it was read: the rate while playing, else 0.
    counted_rate: f64,
    /// The read of the position in flight; the entry's going, or the next read, abandons it.
    reading: Option<glib::JoinHandle<()>>,
}

impl Entry {
    /// The proxies for the player at bus name `name`, refreshing `weak` when either's properties
    /// change and reading the position again when what it was counted from does, or when the
    /// player says it seeked; `None` when it went, or didn't answer in time, before they were made.
    pub async fn connect(
        connection: &gio::DBusConnection,
        name: &str,
        weak: &Weak<Mpris>,
        cancel: &gio::Cancellable,
    ) -> Option<Self> {
        let bus = Bus::Given(connection.clone());
        let open = |iface| {
            let at = Object { name, path: PATH, iface };
            let opening = WatchedProxy::open(&bus, at, cancel);
            async move { opening.await.inspect_err(|e| log::debug!(target: "media", "{e}")).ok() }
        };
        let (root, player) = (open(ROOT).await?, open(PLAYER).await?);
        let (weak, name) = (weak.clone(), name.to_owned());
        let root = root.on_properties_changed(refresher(&weak));
        let player =
            player.on_properties_changed_with(moved(&weak, &name)).on_signal(seeked(&weak, &name));
        Some(Self { root, player, position: None, counted_rate: 0.0, reading: None })
    }

    /// Makes `task`, a read of the position, the one in flight.
    pub fn reading(&mut self, task: glib::JoinHandle<()>) {
        self.reading.replace(task).iter().for_each(|old| old.abort());
    }

    /// Stores a reading of the position, counted on from now at the player's current rate.
    pub fn set_position(&mut self, position: Option<Position>) {
        self.position = position;
        self.counted_rate = self.rate_now();
    }

    /// Moves the reading forward to now at the rate it was counting on at, before a change of
    /// status, track or rate: until the player is asked again, the position then holds where it
    /// was, instead of jumping back to where the reading was taken.
    pub fn reanchor(&mut self) {
        let now = Instant::now();
        let rate = self.counted_rate;
        if let Some(p) = &mut self.position {
            p.seconds += now.saturating_duration_since(p.at).as_secs_f64() * rate;
            p.at = now;
        }
        self.counted_rate = self.rate_now();
    }

    fn rate_now(&self) -> f64 {
        let player = self.player();
        if player.status == "playing" { player.rate } else { 0.0 }
    }

    pub fn player(&self) -> Player {
        let root = |name: &str| dbus::cached(self.root.proxy(), name);
        let player = |name: &str| dbus::cached(self.player.proxy(), name);
        let id = self.player.proxy().name().map(|n| n.to_string()).unwrap_or_default();
        Player { position: self.position, ..convert::player(&id, root, player) }
    }

    pub fn player_proxy(&self) -> gio::DBusProxy {
        self.player.proxy().clone()
    }

    pub fn root_proxy(&self) -> gio::DBusProxy {
        self.root.proxy().clone()
    }
}

impl Drop for Entry {
    fn drop(&mut self) {
        self.reading.iter().for_each(|task| task.abort());
    }
}

fn refresher(weak: &Weak<Mpris>) -> impl Fn() + 'static {
    let weak = weak.clone();
    move || weak.upgrade().iter().for_each(|m| m.refresh())
}

// The handler of the player interface's property changes: a refresh, and a new position when one
// of `MOVES` changed.
fn moved(weak: &Weak<Mpris>, name: &str) -> impl Fn(&glib::Variant) + 'static {
    let (weak, name) = (weak.clone(), name.to_owned());
    move |changed| {
        let Some(m) = weak.upgrade() else { return };
        let dict = glib::VariantDict::new(Some(changed));
        if MOVES.iter().any(|key| dict.contains(key)) {
            if let Some(entry) = m.players.borrow_mut().get_mut(&name) {
                entry.reanchor();
            }
            m.sync_position(&name);
        }
        m.refresh();
    }
}

fn seeked(weak: &Weak<Mpris>, name: &str) -> impl Fn(&str, &glib::Variant) + 'static {
    let (weak, name) = (weak.clone(), name.to_owned());
    move |signal, _| {
        if let (Some(m), "Seeked") = (weak.upgrade(), signal) {
            m.sync_position(&name);
        }
    }
}

/// The player's position now.
pub async fn read_position(player: &gio::DBusProxy) -> Option<Position> {
    let value = dbus::get_property(player, "Position").await.ok()?;
    Some(Position { seconds: convert::position(&value)?, at: Instant::now() })
}
