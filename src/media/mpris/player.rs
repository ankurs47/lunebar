// One player's two proxies, and what listens to them.
use std::rc::Weak;
use std::time::Instant;

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::Mpris;
use crate::dbus;
use crate::media::{Player, Position, convert};

pub const PATH: &str = "/org/mpris/MediaPlayer2";
pub const ROOT: &str = "org.mpris.MediaPlayer2";
pub const PLAYER: &str = "org.mpris.MediaPlayer2.Player";

/// Changes after which the position read earlier no longer holds.
const MOVES: &[&str] = &["PlaybackStatus", "Metadata", "Rate"];

pub struct Entry {
    root: gio::DBusProxy,
    player: gio::DBusProxy,
    /// Read while positions are followed.
    pub position: Option<Position>,
    /// How fast `position` was counting on when it was read: the rate while playing, else 0.
    counted_rate: f64,
}

impl Entry {
    /// The proxies for the player at bus name `name`; `None` when it went, or didn't answer in
    /// time, before they were made.
    pub async fn connect(connection: &gio::DBusConnection, name: &str) -> Option<Self> {
        let proxy = |interface| async move {
            let flags = gio::DBusProxyFlags::DO_NOT_AUTO_START;
            let made =
                gio::DBusProxy::new_future(connection, flags, None, Some(name), PATH, interface);
            let timeout = std::time::Duration::from_millis(dbus::TIMEOUT_MS as u64);
            let proxy = glib::future_with_timeout(timeout, made).await.ok()?.ok()?;
            proxy.set_default_timeout(dbus::TIMEOUT_MS);
            Some(proxy)
        };
        let (root, player) = (proxy(ROOT).await?, proxy(PLAYER).await?);
        Some(Self { root, player, position: None, counted_rate: 0.0 })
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

    /// Refreshes the snapshot when either proxy's properties change, and reads the position again
    /// when what it was counted from does, or when the player says it seeked.
    pub fn watch(&self, weak: &Weak<Mpris>, name: &str, generation: u64) {
        let on_root = changed(weak, name, generation, false);
        self.root.connect_local("g-properties-changed", false, move |args| {
            on_root(args);
            None
        });
        let on_player = changed(weak, name, generation, true);
        self.player.connect_local("g-properties-changed", false, move |args| {
            on_player(args);
            None
        });
        let (weak, name) = (weak.clone(), name.to_owned());
        dbus::on_signal(&self.player, move |signal, _| {
            if let (Some(m), "Seeked") = (Mpris::current_start(&weak, generation), signal) {
                m.sync_position(&name);
            }
        });
    }

    pub fn player(&self) -> Player {
        let root = |name: &str| dbus::cached(&self.root, name);
        let player = |name: &str| dbus::cached(&self.player, name);
        let id = self.player.name().map(|n| n.to_string()).unwrap_or_default();
        Player { position: self.position, ..convert::player(&id, root, player) }
    }

    pub fn player_proxy(&self) -> gio::DBusProxy {
        self.player.clone()
    }

    pub fn root_proxy(&self) -> gio::DBusProxy {
        self.root.clone()
    }
}

type Arguments = [glib::Value];

// The handler of a proxy's `g-properties-changed`: a refresh, and for the player interface a new
// position when one of `MOVES` changed.
fn changed(
    weak: &Weak<Mpris>,
    name: &str,
    generation: u64,
    player: bool,
) -> Box<dyn Fn(&Arguments)> {
    let (weak, name) = (weak.clone(), name.to_owned());
    Box::new(move |args| {
        let Some(m) = Mpris::current_start(&weak, generation) else { return };
        let keys = args.get(1).and_then(|v| v.get::<glib::Variant>().ok());
        let dict = keys.map(|k| glib::VariantDict::new(Some(&k)));
        let moved = dict.is_some_and(|d| MOVES.iter().any(|key| d.contains(key)));
        if player && moved {
            if let Some(entry) = m.players.borrow_mut().get_mut(&name) {
                entry.reanchor();
            }
            m.sync_position(&name);
        }
        m.refresh();
    })
}

/// The player's position now.
pub async fn read_position(player: &gio::DBusProxy) -> Option<Position> {
    let params = (PLAYER, "Position").to_variant();
    let get = "org.freedesktop.DBus.Properties.Get";
    let flags = gio::DBusCallFlags::NO_AUTO_START;
    let reply = player.call_future(get, Some(&params), flags, dbus::TIMEOUT_MS).await.ok()?;
    let (boxed,) = reply.get::<(glib::Variant,)>()?;
    let seconds = convert::position(&dbus::unboxed(boxed))?;
    Some(Position { seconds, at: Instant::now() })
}
