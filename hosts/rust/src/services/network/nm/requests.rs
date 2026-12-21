// What the backend asks NetworkManager. Every request waits for the connection first, then calls
// NetworkManager and, where the outcome comes later, waits for it (waits.rs). Passwords go in the
// call's settings over D-Bus, never on a command line. Errors are reasons a person can read.
use std::collections::HashMap;
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::glib::variant::{ObjectPath, ToVariant};
use gtk::{gio, glib};

use super::super::convert::{self, Model};
use super::super::profiles::{self, NewSettings, ProfileCalls, Target};
use super::super::{Outcome, Request};
use super::NetworkManager;
use super::waits::{self, Until};
use crate::platform::dbus::{self, Object, Properties, Props};

const PROFILE_INTERFACE: &str = "org.freedesktop.NetworkManager.Settings.Connection";

pub fn send(weak: Weak<NetworkManager>, request: Request) -> Outcome {
    // Joins the gate now, not on the first poll: the request is the session's from here.
    let ready = weak.upgrade().and_then(|nm| nm.session(|s| s.ready.wait()));
    Box::pin(async move {
        ready.ok_or("NetworkManager isn't followed")?.await?;
        match request {
            Request::SetWifi(on) => set_wifi(&weak, on).await,
            Request::Scan => scan(&weak).await,
            Request::Join { ssid, password } => join(&weak, &ssid, password.as_deref()).await,
            Request::Forget(ssid) => forget(&weak, &ssid).await,
            Request::Deactivate(path) => deactivate(&weak, &path).await,
            Request::Activate(uuid) => activate(&weak, &uuid).await,
            Request::DeactivateProfile(uuid) => deactivate_profile(&weak, &uuid).await,
        }
    })
}

fn live(weak: &Weak<NetworkManager>) -> Result<Rc<NetworkManager>, String> {
    weak.upgrade().ok_or_else(|| "stopped".to_owned())
}

/// Waits for `until`, checked against the model now first: a fast activation may have finished
/// before NetworkManager's reply arrived.
async fn wait_for(weak: &Weak<NetworkManager>, until: Until) -> Result<(), String> {
    let wait = {
        let nm = live(weak)?;
        let model = nm.model();
        nm.session(|s| s.waits.until(until, &model))
    };
    wait.ok_or("stopped following NetworkManager")?.await
}

fn root(weak: &Weak<NetworkManager>) -> Result<gio::DBusProxy, String> {
    let root = live(weak)?.root_proxy();
    root.ok_or_else(|| "NetworkManager isn't running".to_owned())
}

async fn call(
    proxy: &gio::DBusProxy,
    method: &str,
    args: glib::Variant,
) -> Result<glib::Variant, String> {
    let result = dbus::call_on(proxy, method, Some(&args)).await;
    result.map_err(|e| dbus::readable(&e))
}

fn object(path: &str) -> Result<ObjectPath, String> {
    ObjectPath::try_from(path.to_owned()).map_err(|_| format!("not an object path: {path}"))
}

async fn set_wifi(weak: &Weak<NetworkManager>, on: bool) -> Result<(), String> {
    let root = root(weak)?;
    let set = dbus::set_property(&root, "WirelessEnabled", on.to_variant());
    set.await.map_err(|e| dbus::readable(&e))
}

/// Asks each Wi-Fi device to scan, then waits for the results. A device that refuses (it scanned
/// moments ago) has fresh results already.
async fn scan(weak: &Weak<NetworkManager>) -> Result<(), String> {
    let (before, devices) = {
        let nm = live(weak)?;
        let devices: Vec<gio::DBusProxy> =
            nm.kinds.wireless.paths().iter().filter_map(|p| nm.kinds.wireless.get(p)).collect();
        (waits::last_scan(&nm.model()), devices)
    };
    if devices.is_empty() {
        return Err("no Wi-Fi device".into());
    }
    let mut asked = false;
    for device in &devices {
        asked |= call(device, "RequestScan", no_options()).await.is_ok();
    }
    if !asked {
        return Ok(());
    }
    wait_for(weak, Until::Scanned { before }).await
}

fn no_options() -> glib::Variant {
    (HashMap::<String, glib::Variant>::new(),).to_variant()
}

/// The networks feed's periodic scan; refusals are NetworkManager's rate limit, and ignored.
pub fn request_scans(weak: &Weak<NetworkManager>) {
    let Some(nm) = weak.upgrade() else { return };
    for path in nm.kinds.wireless.paths() {
        if let Some(device) = nm.kinds.wireless.get(&path) {
            glib::spawn_future_local(async move {
                let _ = call(&device, "RequestScan", no_options()).await;
            });
        }
    }
}

/// Joins `ssid`: its saved profile if there is one, else a new profile from the network's security
/// and `password`. Resolves once the connection is up.
async fn join(
    weak: &Weak<NetworkManager>,
    ssid: &str,
    password: Option<&str>,
) -> Result<(), String> {
    let (model, root) = (live(weak)?.model(), root(weak)?);
    let seen = strongest(&model, ssid);
    let first = model.wireless.keys().next().cloned();
    let device = seen.as_ref().map(|s| s.device.clone()).or(first).ok_or("no Wi-Fi device")?;
    let (ap_path, security) = seen.map_or(("/".into(), "open"), |s| (s.access_point, s.security));
    let saved = model.profiles.iter().find(|(_, s)| s.ssid.as_deref() == Some(ssid));
    let target = match saved {
        Some((profile, _)) => Target::Saved(profile.clone()),
        None => Target::New(convert::new_wifi(ssid, security, password)?),
    };
    let calls = DBusProfiles { root, device, access_point: ap_path };
    let wait = |path| wait_for(weak, Until::Activated { path, seen: false });
    profiles::join(&calls, target, wait).await
}

/// Deletes every saved profile for `ssid`. NetworkManager's removal signals update `known`; an
/// active connection on one goes down with it.
async fn forget(weak: &Weak<NetworkManager>, ssid: &str) -> Result<(), String> {
    let (root, saved) = {
        let model = live(weak)?.model();
        let saved: Vec<String> = (model.profiles.iter())
            .filter(|(_, s)| s.ssid.as_deref() == Some(ssid))
            .map(|(path, _)| path.clone())
            .collect();
        (root(weak)?, saved)
    };
    if saved.is_empty() {
        return Err("not saved".to_owned());
    }
    let calls = DBusProfiles { root, device: String::new(), access_point: String::new() };
    profiles::delete_all(&calls, &saved).await
}

/// `ProfileCalls` over NetworkManager's D-Bus, for the device and access point a join uses.
struct DBusProfiles {
    root: gio::DBusProxy,
    device: String,
    access_point: String,
}

impl ProfileCalls for DBusProfiles {
    async fn add_and_activate(&self, settings: NewSettings) -> Result<(String, String), String> {
        let args = (settings, object(&self.device)?, object(&self.access_point)?).to_variant();
        let reply = call(&self.root, "AddAndActivateConnection", args).await?;
        let (profile, active) =
            (reply.get::<(ObjectPath, ObjectPath)>()).ok_or("NetworkManager gave no connection")?;
        Ok((profile.as_str().to_owned(), active.as_str().to_owned()))
    }

    async fn activate(&self, profile: &str) -> Result<String, String> {
        let args = (object(profile)?, object(&self.device)?, object(&self.access_point)?);
        let reply = call(&self.root, "ActivateConnection", args.to_variant()).await?;
        let (active,) = reply.get::<(ObjectPath,)>().ok_or("NetworkManager gave no connection")?;
        Ok(active.as_str().to_owned())
    }

    async fn delete(&self, profile: &str) -> Result<(), String> {
        let at = Object { name: super::NAME, path: profile, iface: PROFILE_INTERFACE };
        let connection = self.root.connection();
        let reply = dbus::call(&connection, at, "Delete", None).await;
        reply.map(drop).map_err(|e| dbus::readable(&e))
    }
}

/// Where a join of a network goes: a Wi-Fi device that sees it, and the access point there.
#[derive(Debug, PartialEq)]
struct Seen {
    device: String,
    access_point: String,
    security: &'static str,
}

/// The strongest access point of `ssid` among those a Wi-Fi device lists as its own, and the
/// network's security, where the model has them.
fn strongest(model: &Model, ssid: &str) -> Option<Seen> {
    let named = |props: &Props| {
        props.value::<Vec<u8>>("Ssid").and_then(|b| convert::ssid(&b)).as_deref() == Some(ssid)
    };
    let strength = |props: &Props| props.value::<u8>("Strength").unwrap_or(0);
    let listed = model.wireless.iter().flat_map(|(device, wireless)| {
        let paths = wireless.value::<Vec<ObjectPath>>("AccessPoints").unwrap_or_default();
        paths.into_iter().map(move |path| (device, path.as_str().to_owned()))
    });
    let (device, path, ap) = listed
        .filter_map(|(device, path)| Some((device, path.clone(), model.access_points.get(&path)?)))
        .filter(|(_, _, ap)| named(ap))
        .max_by_key(|(_, _, ap)| strength(ap))?;
    let flag = |name| ap.value::<u32>(name).unwrap_or(0);
    let security = convert::security(flag("Flags"), flag("WpaFlags"), flag("RsnFlags"));
    Some(Seen { device: device.clone(), access_point: path, security })
}

async fn deactivate(weak: &Weak<NetworkManager>, active: &str) -> Result<(), String> {
    call(&root(weak)?, "DeactivateConnection", (object(active)?,).to_variant()).await.map(drop)
}

/// Activates the profile `uuid` on whatever device NetworkManager picks, and waits for it.
async fn activate(weak: &Weak<NetworkManager>, uuid: &str) -> Result<(), String> {
    let model = live(weak)?.model();
    let profile = model.profiles.iter().find(|(_, s)| s.uuid == uuid).map(|(p, _)| p.clone());
    let profile = profile.ok_or("no such profile")?;
    let args = (object(&profile)?, object("/")?, object("/")?).to_variant();
    let reply = call(&root(weak)?, "ActivateConnection", args).await?;
    let (active,) = reply.get::<(ObjectPath,)>().ok_or("NetworkManager gave no connection")?;
    let path = active.as_str().to_owned();
    wait_for(weak, Until::Activated { path, seen: false }).await
}

async fn deactivate_profile(weak: &Weak<NetworkManager>, uuid: &str) -> Result<(), String> {
    let model = live(weak)?.model();
    let uses = |a: &&Props| a.value::<String>("Uuid").as_deref() == Some(uuid);
    let active = model.active.iter().find(|(_, a)| uses(a)).map(|(p, _)| p.clone());
    deactivate(weak, &active.ok_or("not active")?).await
}

/// Fetches the profile at `path`'s settings, then refreshes. A profile that can't be read is
/// recorded as `None`, so it counts as fetched; one no longer followed when the reply comes is
/// dropped.
pub fn fetch_settings(weak: &Weak<NetworkManager>, path: &str, proxy: &gio::DBusProxy) {
    let (weak, path, proxy) = (weak.clone(), path.to_owned(), proxy.clone());
    glib::spawn_future_local(async move {
        let reply = call(&proxy, "GetSettings", ().to_variant()).await.ok();
        let all = reply.and_then(|r| r.get::<(HashMap<String, HashMap<String, glib::Variant>>,)>());
        let settings = all.and_then(|(all,)| {
            let unboxed = all
                .into_iter()
                .map(|(k, v)| (k, v.into_iter().map(|(n, x)| (n, dbus::unboxed(x))).collect()))
                .collect();
            convert::settings(&unboxed)
        });
        let Some(nm) = weak.upgrade() else { return };
        if nm.kinds.profiles.get(&path).is_none() {
            return;
        }
        nm.settings.borrow_mut().insert(path, settings);
        nm.refresh();
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    fn access_point(ssid: &str, strength: u8) -> Props {
        let mut props = Props::new();
        props.insert("Ssid".into(), ssid.as_bytes().to_vec().to_variant());
        props.insert("Strength".into(), strength.to_variant());
        props
    }

    fn device(access_points: &[&str]) -> Props {
        let paths: Vec<ObjectPath> =
            (access_points.iter()).map(|p| ObjectPath::try_from(*p).expect("a path")).collect();
        Props::from([("AccessPoints".to_owned(), paths.to_variant())])
    }

    #[test]
    fn a_join_goes_to_the_device_that_lists_the_access_point() {
        let mut model = Model::default();
        model.wireless.insert("/dev/1".into(), device(&["/ap/1"]));
        model.wireless.insert("/dev/2".into(), device(&["/ap/2", "/ap/3"]));
        model.access_points.insert("/ap/1".into(), access_point("other", 99));
        model.access_points.insert("/ap/2".into(), access_point("home", 40));
        model.access_points.insert("/ap/3".into(), access_point("home", 70));
        let seen = strongest(&model, "home").expect("seen");
        assert_eq!((seen.device.as_str(), seen.access_point.as_str()), ("/dev/2", "/ap/3"));
        assert_eq!(strongest(&model, "absent"), None);
    }

    #[test]
    fn an_access_point_no_device_lists_is_not_joined() {
        let mut model = Model::default();
        model.wireless.insert("/dev/1".into(), device(&[]));
        model.access_points.insert("/ap/9".into(), access_point("home", 80));
        assert_eq!(strongest(&model, "home"), None);
    }
}
