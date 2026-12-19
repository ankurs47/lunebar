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
mod error;
pub mod feeds;
mod list;
mod location;
mod media;
mod network;
mod power;
mod published;
mod sensors;
mod setter;
mod slot;
mod system;
pub(crate) mod table;
mod tray;

use std::any::Any;
use std::rc::Rc;
use std::time::Duration;

pub use audio::AudioService;
pub use battery::BatteryService;
pub use bluetooth::BluetoothService;
pub use brightness::BrightnessService;
pub use compositor::CompositorService;
pub use error::{action_failed, for_config};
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
use crate::dbus::Bus;
use crate::engine::{HostError, Value};
use crate::icons::apps::Apps;
use crate::location::{Locator, Settings as LocationSettings};
use crate::media::Mpris;
use crate::network::NetworkManager;
use crate::power::{Daemons, Inhibitor};
use crate::sensors::Chips;
use crate::system::Monitor;
use crate::tray::Sni;
use feeds::Feeds;
use slot::{Slot, unknown_option};

/// What an async service method resolves with.
pub type AsyncResult = futures_util::future::LocalBoxFuture<'static, Result<Value, HostError>>;

pub trait Service: Any {
    fn published(&self) -> &Rc<Published>;

    /// Runs the method `method` of the table (or an item method's target) with `args`.
    fn call(&self, method: &str, _: &[Value]) -> Result<Value, HostError> {
        let name = self.published().table().name;
        Err(HostError::invalid(format!("{name}: no method '{method}'")))
    }

    /// Runs one of the table's async methods (or async item methods' targets): its result once
    /// the operation finishes. Errors are `error::action_failed`.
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

    /// Sets one of the options it takes from `services.<name>` (its `Slot`'s), besides `linger`;
    /// the error says what the value should be.
    fn set_option(&self, _: &str, _: &Value) -> Result<(), String> {
        Err("not an option".into())
    }

    /// Takes the option `name` back to its default, when a reload's config leaves it out.
    fn reset_option(&self, _: &str) {}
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
    slots: Vec<Slot>,
    apps: Rc<Apps>,
}

impl Services {
    pub fn new(compositor: Rc<Compositor>) -> Rc<Self> {
        // Each service starts on its first access: the audio server is connected while its feeds
        // run, UPower followed likewise; MPRIS, logind and NetworkManager's name are watched from
        // the first access, and the bar becomes a StatusNotifierHost on the first access of tray.
        let slots = vec![
            Slot::new("audio", &["max_volume"], audio::check_option, true, || {
                AudioService::new(Pulse::new())
            }),
            Slot::new("battery", &[], no_options, true, || {
                BatteryService::new(UPower::new(Bus::System))
            }),
            Slot::new("bluetooth", &[], no_options, true, || {
                BluetoothService::new(Bluez::new(Bus::System))
            }),
            Slot::new("brightness", &["ddc", "min"], brightness::check_option, true, || {
                BrightnessService::new(Displays::new(Bus::System))
            }),
            Slot::new("location", &[], no_options, true, || {
                LocationService::new(Locator::new(LocationSettings::system()))
            }),
            Slot::new("media", &[], no_options, true, || {
                MediaService::new(Mpris::new(Bus::Session))
            }),
            Slot::new("power", &[], no_options, true, || {
                PowerService::new(Daemons::new(Bus::System, |changed| Inhibitor::new(changed)))
            }),
            Slot::new("sensors", &["interval", "temperature"], sensors::check_option, true, || {
                SensorsService::new(Chips::new())
            }),
            Slot::new("system", &["interval"], system::check_option, true, || {
                SystemService::new(Monitor::new())
            }),
            Slot::new("network", &[], no_options, true, || {
                NetworkService::new(NetworkManager::new(Bus::System))
            }),
            Slot::new("tray", &[], no_options, false, || TrayService::new(Sni::new(Bus::Session))),
        ];
        Rc::new(Self { compositor: CompositorService::new(compositor), slots, apps: Apps::new() })
    }

    pub fn apps(&self) -> &Rc<Apps> {
        &self.apps
    }

    pub fn get(&self, name: &str) -> Option<Rc<dyn Service>> {
        match name {
            "compositor" => Some(self.compositor.clone()),
            _ => self.slot(name).map(|slot| slot.service().clone()),
        }
    }

    /// The service `name`, as the type it was made as: tests put fake backends behind it.
    pub fn typed<S: Service>(&self, name: &str) -> Rc<S> {
        let service: Rc<dyn Any> = self.get(name).unwrap_or_else(|| panic!("no service {name}"));
        service.downcast().unwrap_or_else(|_| panic!("service {name} is another type"))
    }

    pub fn compositor(&self) -> &Rc<Compositor> {
        self.compositor.compositor()
    }

    /// Calls `f` after each compositor snapshot, once the runtimes have it.
    pub fn follow_compositor(&self, f: impl Fn() + 'static) {
        self.compositor.follow(f);
    }

    /// Puts `backend` behind `svc.tray`; when that's its first access, the bar never becomes a
    /// host. Tests fake the apps with it.
    pub fn use_tray(&self, backend: Rc<dyn crate::tray::Backend>) {
        let Some(slot) = self.slot("tray") else { return };
        if slot.started().is_some() {
            return self.typed::<TrayService>("tray").use_backend(backend);
        }
        let tray = TrayService::new(backend);
        tray.republish();
        slot.adopt(tray);
    }

    fn slot(&self, name: &str) -> Option<&Slot> {
        self.slots.iter().find(|slot| slot.name() == name)
    }

    /// The services made so far; the compositor always.
    fn started(&self) -> Vec<Rc<dyn Service>> {
        let compositor: Rc<dyn Service> = self.compositor.clone();
        let others = self.slots.iter().filter_map(|slot| slot.started().cloned());
        std::iter::once(compositor).chain(others).collect()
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

    /// Applies `services.<name>` from the config; the error names the option at fault. A service
    /// not made yet takes its options when it is; a made one takes them now.
    pub fn configure(&self, name: &str, options: &Value) -> Result<(), String> {
        if name == "compositor" {
            return check_compositor(options);
        }
        let slot = self.slot(name).ok_or_else(|| format!("services.{name}: no such service"))?;
        slot.configure(slot.check(options)?);
        Ok(())
    }

    /// Applies the config's whole `services`: a service it omits goes back to its defaults, as
    /// after a reload that dropped its options. Nothing changes unless all of it is right.
    pub fn configure_all(&self, services: &Value) -> Result<(), String> {
        let Value::Object(entries) = services else {
            return Err("services: an object of services".into());
        };
        if let Some((name, _)) = entries.iter().find(|(name, _)| self.is_unknown(name)) {
            return Err(format!("services.{name}: no such service"));
        }
        let none = Value::Object(Vec::new());
        let given = |name: &str| entries.iter().find(|(n, _)| n == name).map_or(&none, |(_, o)| o);
        check_compositor(given("compositor"))?;
        let checked = (self.slots.iter())
            .map(|slot| slot.check(given(slot.name())).map(|options| (slot, options)))
            .collect::<Result<Vec<_>, _>>()?;
        for (slot, options) in checked {
            slot.configure(options);
        }
        Ok(())
    }

    fn is_unknown(&self, name: &str) -> bool {
        name != "compositor" && self.slot(name).is_none()
    }
}

// The compositor is always on and takes no options.
fn check_compositor(options: &Value) -> Result<(), String> {
    match options {
        Value::Object(entries) => match entries.first() {
            Some((key, _)) => Err(format!("services.compositor.{key}: {}", unknown_option(&[]))),
            None => Ok(()),
        },
        _ => Err("services.compositor: an object of options".into()),
    }
}

// The check of a service with no options: its keys never get past the slot's.
fn no_options(_: &str, _: &Value) -> Result<(), String> {
    Err("not an option".into())
}

/// `services.<name>.interval`: how often to read, at least a second.
fn interval(value: &Value) -> Result<Duration, String> {
    let seconds = value.as_f64().filter(|s| *s >= 1.0);
    seconds
        .and_then(|s| Duration::try_from_secs_f64(s).ok())
        .ok_or_else(|| "seconds, at least 1".into())
}

fn linger(value: &Value) -> Result<Duration, String> {
    let seconds = value.as_f64();
    seconds
        .and_then(|s| Duration::try_from_secs_f64(s).ok())
        // GLib timers take a u32 of milliseconds.
        .filter(|d| u32::try_from(d.as_millis()).is_ok())
        .ok_or_else(|| "seconds, such as 10".into())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::audio::fake::Fake as AudioFake;

    fn services() -> Rc<Services> {
        Services::new(Compositor::new("generic", |_| None))
    }

    fn options<const N: usize>(entries: [(&str, Value); N]) -> Value {
        Value::object(entries)
    }

    fn started(services: &Services, name: &str) -> bool {
        services.slot(name).is_some_and(|slot| slot.started().is_some())
    }

    #[test]
    fn option_keys_are_checked_without_making_the_service() {
        let services = services();
        let audio = |options: Value| services.configure("audio", &options);
        assert_eq!(audio(options([("max_volume", 150i64.into())])), Ok(()));
        assert_eq!(audio(options([("linger", 0i64.into())])), Ok(()));
        let err = audio(options([("max", 1i64.into())])).expect_err("unknown");
        assert_eq!(err, "services.audio.max: unknown option; options: linger, max_volume");
        let compositor = services.configure("compositor", &options([("linger", 1i64.into())]));
        assert!(compositor.expect_err("always on").contains("takes none"));
        let tray = services.configure("tray", &options([("linger", 1i64.into())]));
        assert!(tray.expect_err("no feeds").contains("takes none"));
        assert!(services.configure("nope", &options::<0>([])).is_err());
        assert!(!started(&services, "audio"), "configuring made nothing");
    }

    #[test]
    fn values_are_checked_before_the_service_is_made() {
        let services = services();
        let audio = |options: Value| services.configure("audio", &options);
        assert!(audio(options([("linger", (-1i64).into())])).is_err());
        assert!(audio(options([("linger", 1e300.into())])).is_err(), "too long, no panic");
        assert!(audio(options([("linger", f64::NAN.into())])).is_err());
        assert!(audio(options([("linger", 5e6.into())])).is_err(), "over u32 ms");
        assert!(audio(options([("max_volume", "x".into())])).is_err());
        assert!(!started(&services, "audio"), "checking made nothing");
    }

    #[test]
    fn a_config_with_a_bad_entry_changes_nothing() {
        let services = services();
        let max_volume = || {
            services.typed::<AudioService>("audio").published().values().get("max_volume").clone()
        };
        let good = options([("audio", options([("max_volume", 150i64.into())]))]);
        services.configure_all(&good).expect("a config");
        assert_eq!(max_volume(), Value::from(150.0));
        let bad = options([
            ("audio", options([("max_volume", 120i64.into())])),
            ("compositor", options([("linger", 1i64.into())])),
        ]);
        assert!(services.configure_all(&bad).is_err());
        assert_eq!(max_volume(), Value::from(150.0), "the reload left it alone");
        let bad = options([("audio", options([("max_volume", "x".into())]))]);
        assert!(services.configure_all(&bad).is_err());
        assert_eq!(max_volume(), Value::from(150.0));
    }

    #[test]
    fn options_wait_for_the_service_and_omitted_ones_go_back_to_their_defaults() {
        let services = services();
        let max_volume = || {
            services.typed::<AudioService>("audio").published().values().get("max_volume").clone()
        };
        services.configure("audio", &options([("max_volume", 150i64.into())])).expect("kept");
        assert!(!started(&services, "audio"));
        assert_eq!(max_volume(), Value::from(150.0), "applied when made");
        services.configure_all(&options::<0>([])).expect("a reload without options");
        assert_eq!(max_volume(), Value::from(100.0), "back to the default");
        services
            .configure_all(&options([("audio", options([("max_volume", 120i64.into())]))]))
            .expect("a reload with one");
        assert_eq!(max_volume(), Value::from(120.0));
    }

    #[test]
    fn configuring_all_leaves_unread_services_unmade() {
        let services = services();
        let config = options([("sensors", options([("interval", 5i64.into())]))]);
        services.configure_all(&config).expect("a config");
        assert!(!started(&services, "sensors") && !started(&services, "audio"));
        let err = services.configure_all(&options([("nope", options::<0>([]))]));
        assert_eq!(err, Err("services.nope: no such service".into()));
    }

    #[test]
    fn a_service_made_with_a_fake_backend_keeps_its_options() {
        let services = services();
        services.configure("audio", &options([("max_volume", 150i64.into())])).expect("kept");
        services.typed::<AudioService>("audio").use_backend(Rc::new(AudioFake::default()));
        let audio = services.typed::<AudioService>("audio");
        assert_eq!(*audio.published().values().get("max_volume"), Value::from(150.0));
    }

    #[test]
    fn only_started_services_are_described() {
        let services = services();
        let names = |v: Value| match v {
            Value::Array(items) => {
                items.iter().map(|s| s.get("name").as_str().unwrap_or("").to_owned()).collect()
            }
            _ => Vec::new(),
        };
        assert_eq!(names(services.describe()), ["compositor"]);
        services.typed::<AudioService>("audio");
        assert_eq!(names(services.describe()), ["compositor", "audio"]);
        let audio = &services.describe();
        let Value::Array(items) = audio else { panic!("a list") };
        assert!(matches!(items[1].get("feeds"), Value::Array(f) if !f.is_empty()));
    }
}
