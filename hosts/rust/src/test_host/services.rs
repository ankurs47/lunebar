// Fake service backends for JS tests (`lunebar --test`).
use std::cell::Cell;
use std::rc::Rc;

use crate::bridge::Bridge;
use crate::services::audio::fake::{Fake as AudioFake, snapshot_of as audio_snapshot};
use crate::services::battery::fake::{Fake as BatteryFake, snapshot_of as battery_snapshot};
use crate::services::bluetooth::fake::{Fake as BluetoothFake, snapshot_of as bluetooth_snapshot};
use crate::services::brightness::fake::{
    Fake as BrightnessFake, snapshot_of as brightness_snapshot,
};
use crate::services::compositor::caps::{Cap, Caps};
use crate::services::compositor::fake::Fake as CompositorFake;
use crate::services::compositor::items::{Window, Workspace};
use crate::services::location::fake::{Fake as LocationFake, snapshot_of as location_snapshot};
use crate::services::media::fake::{Fake as MediaFake, snapshot_of as media_snapshot};
use crate::services::network::fake::{Fake as NetworkFake, snapshot_of as network_snapshot};
use crate::services::power::fake::{Fake as PowerFake, snapshot_of as power_snapshot};
use crate::services::sensors::fake::{Fake as SensorsFake, snapshot_of as sensors_snapshot};
use crate::services::system::fake::{Fake as SystemFake, snapshot_of as system_snapshot};
use crate::services::tray::fake::Fake as TrayFake;
use crate::services::{
    AudioService, BatteryService, BluetoothService, BrightnessService, LocationService,
    MediaService, NetworkService, PowerService, SensorsService, SystemService, TrayService,
};
use crate::value::{HostError, Value};

/// A fake backend and whether it has replaced the service's real backend yet.
struct FakeSlot<F> {
    fake: Rc<F>,
    installed: Cell<bool>,
}

impl<F: Default> Default for FakeSlot<F> {
    fn default() -> Self {
        Self { fake: Rc::new(F::default()), installed: Cell::new(false) }
    }
}

impl<F> FakeSlot<F> {
    fn set(&self, b: &Bridge, set: impl FnOnce(&F), install: impl FnOnce(&Bridge, Rc<F>)) {
        set(&self.fake);
        if !self.installed.replace(true) {
            install(b, self.fake.clone());
        }
    }
}

#[derive(Default)]
pub(super) struct Fakes {
    compositor: Rc<CompositorFake>,
    audio: FakeSlot<AudioFake>,
    battery: FakeSlot<BatteryFake>,
    location: FakeSlot<LocationFake>,
    media: FakeSlot<MediaFake>,
    power: FakeSlot<PowerFake>,
    network: FakeSlot<NetworkFake>,
    bluetooth: FakeSlot<BluetoothFake>,
    brightness: FakeSlot<BrightnessFake>,
    system: FakeSlot<SystemFake>,
    sensors: FakeSlot<SensorsFake>,
    tray: FakeSlot<TrayFake>,
}

macro_rules! install_fake {
    ($slot:expr, $b:expr, $svc:ty, $name:literal, $set:expr) => {
        $slot.set($b, $set, |b, f| b.services().typed::<$svc>($name).use_backend(f))
    };
}

impl Fakes {
    pub(super) fn fake_service(
        &self,
        b: &Bridge,
        name: &str,
        snapshot: &Value,
        options: &Value,
    ) -> Result<Value, HostError> {
        if options.get("on_follow").as_bool().unwrap_or(false) {
            return self.set_on_follow(name, snapshot);
        }
        match name {
            "compositor" => return self.fake_compositor(b, snapshot),
            "audio" => install_fake!(self.audio, b, AudioService, "audio", |f| f
                .set(audio_snapshot(snapshot))),
            "battery" => install_fake!(self.battery, b, BatteryService, "battery", |f| f
                .set(battery_snapshot(snapshot))),
            "location" => install_fake!(self.location, b, LocationService, "location", |f| f
                .set(location_snapshot(snapshot))),
            "brightness" => {
                install_fake!(self.brightness, b, BrightnessService, "brightness", |f| f
                    .set(brightness_snapshot(snapshot)))
            }
            "sensors" => install_fake!(self.sensors, b, SensorsService, "sensors", |f| f
                .set(sensors_snapshot(snapshot))),
            "system" => install_fake!(self.system, b, SystemService, "system", |f| f
                .set(system_snapshot(snapshot))),
            "media" => install_fake!(self.media, b, MediaService, "media", |f| f
                .set(media_snapshot(snapshot))),
            "power" => install_fake!(self.power, b, PowerService, "power", |f| f
                .set(power_snapshot(snapshot))),
            "network" => install_fake!(self.network, b, NetworkService, "network", |f| f
                .set(network_snapshot(snapshot))),
            "bluetooth" => install_fake!(self.bluetooth, b, BluetoothService, "bluetooth", |f| f
                .set(bluetooth_snapshot(snapshot))),
            "tray" => install_fake!(self.tray, b, TrayService, "tray", |f| f.set(snapshot)),
            other => return Err(HostError::invalid(format!("no fake service '{other}'"))),
        }
        Ok(Value::Null)
    }

    pub(super) fn service_requests(&self, name: &str) -> Result<Value, HostError> {
        Ok(match name {
            "compositor" => debug_texts(&self.compositor.take_commands()),
            "audio" => debug_texts(&self.audio.fake.take_requests()),
            "brightness" => {
                let pair = |(id, level): (String, u32)| Value::Array(vec![id.into(), level.into()]);
                Value::Array(self.brightness.fake.take_requests().into_iter().map(pair).collect())
            }
            "media" => debug_texts(&self.media.fake.take_requests()),
            "power" => {
                Value::Array(self.power.fake.take_requests().into_iter().map(Value::from).collect())
            }
            "network" => debug_texts(&self.network.fake.take_requests()),
            "bluetooth" => debug_texts(&self.bluetooth.fake.take_requests()),
            "tray" => debug_texts(&self.tray.fake.take_requests()),
            other => return Err(HostError::invalid(format!("no fake requests for '{other}'"))),
        })
    }

    pub(super) fn service_following(&self, name: &str) -> Result<Value, HostError> {
        Ok(match name {
            "audio" => {
                let f = self.audio.fake.following();
                Value::object([("devices", f.devices.into()), ("streams", f.streams.into())])
            }
            "battery" => self.battery.fake.following().into(),
            "location" => self.location.fake.following().into(),
            "brightness" => {
                let f = self.brightness.fake.following();
                Value::object([("levels", f.levels.into()), ("live", f.live.into())])
            }
            "sensors" => self.sensors.fake.following().into(),
            "system" => {
                let f = self.system.fake.following();
                Value::object([
                    ("totals", f.totals.into()),
                    ("details", f.details.into()),
                    ("processes", f.processes.into()),
                ])
            }
            "media" => {
                let f = self.media.fake.following();
                Value::object([("players", f.players.into()), ("position", f.position.into())])
            }
            "network" => {
                let f = self.network.fake.following();
                Value::object([
                    ("state", f.state.into()),
                    ("networks", f.networks.into()),
                    ("rates", f.rates.into()),
                ])
            }
            "bluetooth" => {
                let f = self.bluetooth.fake.following();
                Value::object([("devices", f.devices.into()), ("discovery", f.discovery.into())])
            }
            "tray" => self.tray.fake.following().into(),
            other => return Err(HostError::invalid(format!("no fake following for '{other}'"))),
        })
    }

    fn set_on_follow(&self, name: &str, snapshot: &Value) -> Result<Value, HostError> {
        match name {
            "brightness" => {
                self.brightness.fake.set_on_follow(brightness_snapshot(snapshot));
                Ok(Value::Null)
            }
            other => Err(HostError::invalid(format!("'{other}' has no on_follow option"))),
        }
    }

    fn fake_compositor(&self, b: &Bridge, state: &Value) -> Result<Value, HostError> {
        let caps = state
            .strings("caps")
            .iter()
            .map(|n| Cap::from_name(n).ok_or_else(|| HostError::invalid(format!("no cap {n}"))))
            .collect::<Result<Vec<_>, _>>()?;
        let workspaces = state.get("workspaces").items().iter().map(workspace).collect();
        let windows = state.get("windows").items().iter().map(window).collect();
        b.services().compositor().fake(
            self.compositor.clone(),
            Caps::of(&caps),
            workspaces,
            windows,
        );
        Ok(Value::Null)
    }
}

// Each item as Rust debug text.
fn debug_texts(items: &[impl std::fmt::Debug]) -> Value {
    Value::Array(items.iter().map(|i| format!("{i:?}").into()).collect())
}

fn flag(v: &Value, key: &str) -> bool {
    v.get(key).as_bool().unwrap_or(false)
}

fn workspace(v: &Value) -> Workspace {
    Workspace {
        id: v.string("id").unwrap_or_default(),
        index: v.get("index").as_i64().and_then(|i| u32::try_from(i).ok()).unwrap_or(1),
        name: v.string("name"),
        output: v.string("output"),
        active: flag(v, "active"),
        focused: flag(v, "focused"),
        urgent: flag(v, "urgent"),
    }
}

fn window(v: &Value) -> Window {
    Window {
        id: v.string("id").unwrap_or_default(),
        title: v.string("title").unwrap_or_default(),
        app_id: v.string("app_id").unwrap_or_default(),
        workspace: v.string("workspace"),
        output: v.string("output"),
        focused: flag(v, "focused"),
        urgent: flag(v, "urgent"),
        floating: flag(v, "floating"),
        fullscreen: flag(v, "fullscreen"),
        column: v.get("column").as_i64().and_then(|c| u32::try_from(c).ok()),
    }
}
