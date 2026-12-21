// What the backend asks of a player: its methods and writable properties.
use std::rc::Weak;

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::super::{Command, Request};
use super::{Mpris, convert};
use crate::platform::dbus;

/// Waits for the session to be ready (its players known), then asks the player. The wait gives up
/// with the gate's own timeout and the call with the D-Bus one.
pub(super) async fn send(
    ready: Option<impl Future<Output = Result<(), String>> + 'static>,
    weak: Weak<Mpris>,
    request: Request,
) -> Result<(), String> {
    ready.ok_or("the media players aren't followed")?.await?;
    let id = match &request {
        Request::Command(id, _)
        | Request::Volume(id, _)
        | Request::Shuffle(id, _)
        | Request::Repeat(id, _)
        | Request::Position(id, _) => id.clone(),
    };
    let mpris = weak.upgrade().ok_or("the media backend is gone")?;
    let proxies = mpris.with_entry(&id, |e| (e.root_proxy(), e.player_proxy()));
    drop(mpris);
    let (root, player) = proxies.ok_or_else(|| format!("{id} isn't running"))?;
    let seeks = matches!(request, Request::Position(..));
    let result = run(&root, &player, request).await.map_err(|e| dbus::readable(&e));
    // Not every player says `Seeked` after `SetPosition`.
    if let (true, true, Some(m)) = (seeks, result.is_ok(), weak.upgrade()) {
        m.sync_position(&id);
    }
    result
}

async fn run(
    root: &gio::DBusProxy,
    player: &gio::DBusProxy,
    request: Request,
) -> Result<(), glib::Error> {
    match request {
        Request::Command(_, Command::Raise) => call(root, "Raise", None).await,
        Request::Command(_, command) => call(player, method(command), None).await,
        Request::Volume(_, percent) => set(player, "Volume", (percent / 100.0).max(0.0)).await,
        Request::Shuffle(_, on) => set(player, "Shuffle", on).await,
        Request::Repeat(_, repeat) => set(player, "LoopStatus", convert::loop_status(repeat)).await,
        Request::Position(_, seconds) => seek_to(player, seconds).await,
    }
}

fn method(command: Command) -> &'static str {
    match command {
        Command::Play => "Play",
        Command::Pause => "Pause",
        Command::PlayPause => "PlayPause",
        Command::Stop => "Stop",
        Command::Next => "Next",
        Command::Previous => "Previous",
        Command::Raise => "Raise",
    }
}

async fn call(
    proxy: &gio::DBusProxy,
    method: &str,
    parameters: Option<&glib::Variant>,
) -> Result<(), glib::Error> {
    dbus::call_on(proxy, method, parameters).await.map(drop)
}

async fn set(
    proxy: &gio::DBusProxy,
    property: &str,
    value: impl glib::variant::ToVariant,
) -> Result<(), glib::Error> {
    dbus::set_property(proxy, property, value.to_variant()).await
}

// `SetPosition` names the track it's for, so a seek that comes late can't land in the next one.
async fn seek_to(player: &gio::DBusProxy, seconds: f64) -> Result<(), glib::Error> {
    let metadata = dbus::cached(player, "Metadata").and_then(|m| m.get::<dbus::Props>());
    let track = metadata.as_ref().and_then(|m| m.get("mpris:trackid")).cloned();
    let path = track.and_then(|t| {
        let path = t.get::<glib::variant::ObjectPath>().map(|p| p.as_str().to_owned());
        path.or_else(|| t.get::<String>())
    });
    let path = path.and_then(|p| glib::variant::ObjectPath::try_from(p).ok());
    let Some(path) = path else {
        return Err(glib::Error::new(gio::IOErrorEnum::InvalidArgument, "no track to seek in"));
    };
    let micros = (seconds * 1e6).round() as i64;
    call(player, "SetPosition", Some(&(path, micros).to_variant())).await
}
