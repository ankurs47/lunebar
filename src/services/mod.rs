// Built-in services (services.md) on a shared core (architecture.md, "Service base"): each has a
// field table, publishes its values, and pushes changes to the runtimes subscribed to it. One
// instance per process, made on first access and kept across reloads. A service that works on
// demand has feeds, leased by the JS wrapper while their fields are read; the compositor is
// always on.
mod audio;
mod backed;
mod battery;
mod bluetooth;
mod brightness;
mod compositor;
pub mod feeds;
mod list;
mod location;
mod media;
mod network;
mod power;
mod published;
mod sensors;
mod setter;
mod system;
pub(crate) mod table;
mod tray;

use std::cell::OnceCell;
use std::rc::Rc;
use std::time::Duration;

pub use audio::AudioService;
pub use battery::BatteryService;
pub use bluetooth::BluetoothService;
pub use brightness::BrightnessService;
pub use compositor::CompositorService;
pub use location::LocationService;
pub use media::MediaService;
pub use network::NetworkService;
pub use power::PowerService;
pub use published::{Published, Subscription};
pub use sensors::SensorsService;
pub use system::SystemService;
pub use tray::TrayService;

use crate::audio::Pulse;
use crate::battery::UPower;
use crate::bluetooth::Bluez;
use crate::brightness::Displays;
use crate::compositor::Compositor;
use crate::engine::{HostError, Value};
use crate::icons::apps::Apps;
use crate::location::{Locator, Settings as LocationSettings};
use crate::media::Mpris;
use crate::network::NetworkManager;
use crate::power::Daemons;
use crate::sensors::Chips;
use crate::system::Monitor;
use crate::tray::Sni;
use feeds::Feeds;

/// What an async service method resolves with.
pub type AsyncResult = futures_util::future::LocalBoxFuture<'static, Result<Value, HostError>>;

pub trait Service {
    fn published(&self) -> &Rc<Published>;

    /// Runs the method `method` of the table (or an item method's target) with `args`.
    fn call(&self, method: &str, _: &[Value]) -> Result<Value, HostError> {
        let name = self.published().table().name;
        Err(HostError::invalid(format!("{name}: no method '{method}'")))
    }

    /// Runs one of the table's async methods (or async item methods' targets): its result once
    /// the operation finishes. Errors are `HostError::action_failed`.
    fn call_async(&self, method: &str, _: &[Value]) -> AsyncResult {
        let name = self.published().table().name;
        failed(HostError::invalid(format!("{name}: no async method '{method}'")))
    }

    /// Its feeds; none for an always-on service.
    fn feeds(&self) -> Option<&Rc<Feeds>> {
        None
    }

    /// Writes `value` to the writable `field` of the service, or of the item `id` in `list`.
    fn write(&self, _: Option<&str>, _: &Value, field: &str, _: &Value) -> Result<(), HostError> {
        Err(HostError::invalid(format!("{field} isn't writable")))
    }

    /// The options it takes from `services.<name>`, besides `linger`.
    fn option_names(&self) -> &'static [&'static str] {
        &[]
    }

    /// Sets one of `option_names`; the error says what the value should be.
    fn set_option(&self, _: &str, _: &Value) -> Result<(), String> {
        Err("not an option".into())
    }
}

/// An async method's result when it fails before starting.
pub fn failed(e: HostError) -> AsyncResult {
    Box::pin(std::future::ready(Err(e)))
}

/// Argument `i` of `method` of `service`, which must be an id.
pub fn id_arg<'a>(
    service: &str,
    method: &str,
    args: &'a [Value],
    i: usize,
) -> Result<&'a str, HostError> {
    args.get(i).and_then(Value::as_str).ok_or_else(|| {
        HostError::invalid(format!("{service}: {method}: argument {} must be an id", i + 1))
    })
}

/// The process's services, by the name JS reaches them by (`svc.compositor`), and the installed
/// apps, which outlive runtimes too.
pub struct Services {
    compositor: Rc<CompositorService>,
    audio: OnceCell<Rc<AudioService>>,
    battery: OnceCell<Rc<BatteryService>>,
    bluetooth: OnceCell<Rc<BluetoothService>>,
    brightness: OnceCell<Rc<BrightnessService>>,
    location: OnceCell<Rc<LocationService>>,
    media: OnceCell<Rc<MediaService>>,
    power: OnceCell<Rc<PowerService>>,
    sensors: OnceCell<Rc<SensorsService>>,
    system: OnceCell<Rc<SystemService>>,
    network: OnceCell<Rc<NetworkService>>,
    tray: OnceCell<Rc<TrayService>>,
    apps: Rc<Apps>,
}

impl Services {
    pub fn new(compositor: Rc<Compositor>) -> Rc<Self> {
        Rc::new(Self {
            compositor: CompositorService::new(compositor),
            audio: OnceCell::new(),
            battery: OnceCell::new(),
            bluetooth: OnceCell::new(),
            brightness: OnceCell::new(),
            location: OnceCell::new(),
            media: OnceCell::new(),
            power: OnceCell::new(),
            sensors: OnceCell::new(),
            system: OnceCell::new(),
            network: OnceCell::new(),
            tray: OnceCell::new(),
            apps: Apps::new(),
        })
    }

    pub fn apps(&self) -> &Rc<Apps> {
        &self.apps
    }

    pub fn get(&self, name: &str) -> Option<Rc<dyn Service>> {
        match name {
            "compositor" => Some(self.compositor.clone()),
            "audio" => Some(self.audio().clone()),
            "battery" => Some(self.battery().clone()),
            "bluetooth" => Some(self.bluetooth().clone()),
            "brightness" => Some(self.brightness().clone()),
            "location" => Some(self.location().clone()),
            "media" => Some(self.media().clone()),
            "power" => Some(self.power().clone()),
            "sensors" => Some(self.sensors().clone()),
            "system" => Some(self.system().clone()),
            "network" => Some(self.network().clone()),
            "tray" => Some(self.tray().clone()),
            _ => None,
        }
    }

    pub fn compositor(&self) -> &Rc<Compositor> {
        self.compositor.compositor()
    }

    /// Calls `f` after each compositor snapshot, once the runtimes have it.
    pub fn follow_compositor(&self, f: impl Fn() + 'static) {
        self.compositor.follow(f);
    }

    /// `svc.audio`, connected to the audio server while its feeds run.
    pub fn audio(&self) -> &Rc<AudioService> {
        self.audio.get_or_init(|| AudioService::new(Pulse::new()))
    }

    /// `svc.battery`, following UPower while its feed runs.
    pub fn battery(&self) -> &Rc<BatteryService> {
        self.battery.get_or_init(|| BatteryService::new(UPower::new()))
    }

    /// `svc.bluetooth`: BlueZ followed while its feed runs or discovery is held.
    pub fn bluetooth(&self) -> &Rc<BluetoothService> {
        self.bluetooth.get_or_init(|| BluetoothService::new(Bluez::new()))
    }

    /// `svc.brightness`: backlights and DDC/CI monitors read while its feed runs.
    pub fn brightness(&self) -> &Rc<BrightnessService> {
        self.brightness.get_or_init(|| BrightnessService::new(Displays::new()))
    }

    /// `svc.location`: GeoClue, or the time zone, while its feed runs.
    pub fn location(&self) -> &Rc<LocationService> {
        self.location.get_or_init(|| LocationService::new(Locator::new(LocationSettings::system())))
    }

    /// `svc.media`: the MPRIS players on the session bus, followed from the first access.
    pub fn media(&self) -> &Rc<MediaService> {
        self.media.get_or_init(|| MediaService::new(Mpris::new()))
    }

    /// `svc.power`: logind watched from the first access, power profiles while its feed runs.
    pub fn power(&self) -> &Rc<PowerService> {
        self.power.get_or_init(|| PowerService::new(Daemons::new()))
    }

    /// `svc.sensors`: hwmon read while its feed runs.
    pub fn sensors(&self) -> &Rc<SensorsService> {
        self.sensors.get_or_init(|| SensorsService::new(Chips::new()))
    }

    /// `svc.system`: /proc read while its feeds run.
    pub fn system(&self) -> &Rc<SystemService> {
        self.system.get_or_init(|| SystemService::new(Monitor::new()))
    }

    /// `svc.network`: NetworkManager's name watched from the first access, the rest while its
    /// feeds run.
    pub fn network(&self) -> &Rc<NetworkService> {
        self.network.get_or_init(|| NetworkService::new(NetworkManager::new()))
    }

    /// `svc.tray`: the bar becomes a StatusNotifierHost on the first access.
    pub fn tray(&self) -> &Rc<TrayService> {
        self.tray.get_or_init(|| TrayService::new(Sni::new()))
    }

    /// Puts `backend` behind `svc.tray`; when that's its first access, the bar never becomes a
    /// host. Tests fake the apps with it.
    pub fn use_tray(&self, backend: Rc<dyn crate::tray::Backend>) {
        match self.tray.get() {
            Some(tray) => tray.use_backend(backend),
            None => {
                let tray = TrayService::new(backend);
                tray.republish();
                let _ = self.tray.set(tray);
            }
        }
    }

    /// The services made so far; the compositor always.
    fn started(&self) -> Vec<Rc<dyn Service>> {
        let compositor: Rc<dyn Service> = self.compositor.clone();
        let others: [Option<Rc<dyn Service>>; 11] = [
            self.audio.get().map(|s| s.clone() as Rc<dyn Service>),
            self.battery.get().map(|s| s.clone() as Rc<dyn Service>),
            self.bluetooth.get().map(|s| s.clone() as Rc<dyn Service>),
            self.brightness.get().map(|s| s.clone() as Rc<dyn Service>),
            self.location.get().map(|s| s.clone() as Rc<dyn Service>),
            self.media.get().map(|s| s.clone() as Rc<dyn Service>),
            self.power.get().map(|s| s.clone() as Rc<dyn Service>),
            self.sensors.get().map(|s| s.clone() as Rc<dyn Service>),
            self.system.get().map(|s| s.clone() as Rc<dyn Service>),
            self.network.get().map(|s| s.clone() as Rc<dyn Service>),
            self.tray.get().map(|s| s.clone() as Rc<dyn Service>),
        ];
        std::iter::once(compositor).chain(others.into_iter().flatten()).collect()
    }

    /// Each started service with its subscribers and its feeds' states, for `lunebar msg services`.
    pub fn describe(&self) -> Value {
        let feed = |(name, state, readers): (&str, &str, usize)| {
            Value::object([
                ("name", name.into()),
                ("state", state.into()),
                ("readers", (readers as i64).into()),
            ])
        };
        let service = |service: Rc<dyn Service>| {
            let feeds = service.feeds().map(|f| f.describe()).unwrap_or_default();
            Value::object([
                ("name", service.published().table().name.into()),
                ("subscribers", (service.published().subscriber_count() as i64).into()),
                ("feeds", Value::Array(feeds.into_iter().map(feed).collect())),
            ])
        };
        Value::Array(self.started().into_iter().map(service).collect())
    }

    /// Applies `services.<name>` from the config; the error names the option at fault.
    pub fn configure(&self, name: &str, options: &Value) -> Result<(), String> {
        let service = self.get(name).ok_or_else(|| format!("services.{name}: no such service"))?;
        let Value::Object(entries) = options else {
            return Err(format!("services.{name}: an object of options"));
        };
        for (key, value) in entries {
            let result = match (key.as_str(), service.feeds()) {
                ("linger", Some(feeds)) => linger(value).map(|l| feeds.set_linger(l)),
                (key, _) if service.option_names().contains(&key) => service.set_option(key, value),
                _ => Err(unknown_option(service.as_ref())),
            };
            result.map_err(|e| format!("services.{name}.{key}: {e}"))?;
        }
        Ok(())
    }
}

fn linger(value: &Value) -> Result<Duration, String> {
    let seconds = value.as_f64();
    seconds
        .and_then(|s| Duration::try_from_secs_f64(s).ok())
        // GLib timers take a u32 of milliseconds.
        .filter(|d| u32::try_from(d.as_millis()).is_ok())
        .ok_or_else(|| "seconds, such as 10".into())
}

fn unknown_option(service: &dyn Service) -> String {
    let mut names: Vec<&str> = service.option_names().to_vec();
    if service.feeds().is_some() {
        names.insert(0, "linger");
    }
    if names.is_empty() {
        "unknown option; it takes none".into()
    } else {
        format!("unknown option; options: {}", names.join(", "))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn options_are_checked_by_name_and_value() {
        let services = Services::new(Compositor::new("generic", |_| None));
        let audio = |options: Value| services.configure("audio", &options);
        assert_eq!(audio(Value::object([("max_volume", 150i64.into())])), Ok(()));
        assert_eq!(audio(Value::object([("linger", 0i64.into())])), Ok(()));
        let err = audio(Value::object([("max", 1i64.into())])).expect_err("unknown");
        assert_eq!(err, "services.audio.max: unknown option; options: linger, max_volume");
        assert!(audio(Value::object([("linger", (-1i64).into())])).is_err());
        assert!(audio(Value::object([("linger", 1e300.into())])).is_err(), "too long, no panic");
        assert!(audio(Value::object([("linger", f64::NAN.into())])).is_err());
        assert!(audio(Value::object([("linger", 5e6.into())])).is_err(), "over u32 ms");
        let compositor =
            services.configure("compositor", &Value::object([("linger", 1i64.into())]));
        assert!(compositor.expect_err("always on").contains("takes none"));
        assert!(services.configure("nope", &Value::object::<&str>([])).is_err());
    }

    #[test]
    fn only_started_services_are_described() {
        let services = Services::new(Compositor::new("generic", |_| None));
        let names = |v: Value| match v {
            Value::Array(items) => {
                items.iter().map(|s| s.get("name").as_str().unwrap_or("").to_owned()).collect()
            }
            _ => Vec::new(),
        };
        assert_eq!(names(services.describe()), ["compositor"]);
        services.audio();
        assert_eq!(names(services.describe()), ["compositor", "audio"]);
        let audio = &services.describe();
        let Value::Array(items) = audio else { panic!("a list") };
        assert!(matches!(items[1].get("feeds"), Value::Array(f) if !f.is_empty()));
    }
}
