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

impl Fakes {
    pub(super) fn fake_compositor(&self, b: &Bridge, state: &Value) -> Result<Value, HostError> {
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

    pub(super) fn compositor_commands(&self) -> Value {
        debug_texts(&self.compositor.take_commands())
    }

    pub(super) fn fake_audio(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.audio.set(
            b,
            |f| f.set(audio_snapshot(snapshot)),
            |b, f| b.services().typed::<AudioService>("audio").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn audio_requests(&self) -> Value {
        debug_texts(&self.audio.fake.take_requests())
    }

    pub(super) fn audio_following(&self) -> Value {
        let f = self.audio.fake.following();
        Value::object([("devices", f.devices.into()), ("streams", f.streams.into())])
    }

    pub(super) fn fake_battery(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.battery.set(
            b,
            |f| f.set(battery_snapshot(snapshot)),
            |b, f| b.services().typed::<BatteryService>("battery").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn battery_following(&self) -> Value {
        self.battery.fake.following().into()
    }

    pub(super) fn fake_location(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.location.set(
            b,
            |f| f.set(location_snapshot(snapshot)),
            |b, f| b.services().typed::<LocationService>("location").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn location_following(&self) -> Value {
        self.location.fake.following().into()
    }

    pub(super) fn fake_brightness(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.brightness.set(
            b,
            |f| f.set(brightness_snapshot(snapshot)),
            |b, f| b.services().typed::<BrightnessService>("brightness").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn fake_brightness_on_follow(&self, snapshot: &Value) -> Result<Value, HostError> {
        self.brightness.fake.set_on_follow(brightness_snapshot(snapshot));
        Ok(Value::Null)
    }

    pub(super) fn brightness_requests(&self) -> Value {
        let pair = |(id, level): (String, u32)| Value::Array(vec![id.into(), level.into()]);
        Value::Array(self.brightness.fake.take_requests().into_iter().map(pair).collect())
    }

    pub(super) fn brightness_following(&self) -> Value {
        let f = self.brightness.fake.following();
        Value::object([("levels", f.levels.into()), ("live", f.live.into())])
    }

    pub(super) fn fake_sensors(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.sensors.set(
            b,
            |f| f.set(sensors_snapshot(snapshot)),
            |b, f| b.services().typed::<SensorsService>("sensors").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn sensors_following(&self) -> Value {
        self.sensors.fake.following().into()
    }

    pub(super) fn fake_system(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.system.set(
            b,
            |f| f.set(system_snapshot(snapshot)),
            |b, f| b.services().typed::<SystemService>("system").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn system_following(&self) -> Value {
        let f = self.system.fake.following();
        Value::object([
            ("totals", f.totals.into()),
            ("details", f.details.into()),
            ("processes", f.processes.into()),
        ])
    }

    pub(super) fn fake_media(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.media.set(
            b,
            |f| f.set(media_snapshot(snapshot)),
            |b, f| b.services().typed::<MediaService>("media").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn media_requests(&self) -> Value {
        debug_texts(&self.media.fake.take_requests())
    }

    pub(super) fn media_following(&self) -> Value {
        let f = self.media.fake.following();
        Value::object([("players", f.players.into()), ("position", f.position.into())])
    }

    pub(super) fn fake_power(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.power.set(
            b,
            |f| f.set(power_snapshot(snapshot)),
            |b, f| b.services().typed::<PowerService>("power").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn power_requests(&self) -> Value {
        Value::Array(self.power.fake.take_requests().into_iter().map(Value::from).collect())
    }

    pub(super) fn fake_network(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.network.set(
            b,
            |f| f.set(network_snapshot(snapshot)),
            |b, f| b.services().typed::<NetworkService>("network").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn network_requests(&self) -> Value {
        debug_texts(&self.network.fake.take_requests())
    }

    pub(super) fn network_following(&self) -> Value {
        let f = self.network.fake.following();
        Value::object([
            ("state", f.state.into()),
            ("networks", f.networks.into()),
            ("rates", f.rates.into()),
        ])
    }

    pub(super) fn fake_bluetooth(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.bluetooth.set(
            b,
            |f| f.set(bluetooth_snapshot(snapshot)),
            |b, f| b.services().typed::<BluetoothService>("bluetooth").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn bluetooth_requests(&self) -> Value {
        debug_texts(&self.bluetooth.fake.take_requests())
    }

    pub(super) fn bluetooth_following(&self) -> Value {
        let f = self.bluetooth.fake.following();
        Value::object([("devices", f.devices.into()), ("discovery", f.discovery.into())])
    }

    pub(super) fn fake_tray(&self, b: &Bridge, snapshot: &Value) -> Result<Value, HostError> {
        self.tray.set(
            b,
            |f| f.set(snapshot),
            |b, f| b.services().typed::<TrayService>("tray").use_backend(f),
        );
        Ok(Value::Null)
    }

    pub(super) fn tray_requests(&self) -> Value {
        debug_texts(&self.tray.fake.take_requests())
    }

    pub(super) fn tray_following(&self) -> Value {
        self.tray.fake.following().into()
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
