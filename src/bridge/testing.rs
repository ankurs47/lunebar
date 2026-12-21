// Host functions for JS tests only (`lunebar --test`): files in a temp folder, a Unix socket
// server to test clients against and a fake compositor. Never installed for a config.
use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::path::Path;
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::prelude::*;
use gtk::{gio, glib};
use gtk4_layer_shell::{Edge, LayerShell};

use super::bindings::{HostFuture, testing as host_testing};
use super::guards::Widget;
use super::{Bridge, Events, Handle, IpcKind};
use crate::app::styles::Styles;
use crate::audio::fake::{Fake as AudioFake, snapshot_of};
use crate::battery::fake::{Fake as BatteryFake, snapshot_of as battery_snapshot};
use crate::bluetooth::fake::{Fake as BluetoothFake, snapshot_of as bluetooth_snapshot};
use crate::brightness::fake::{Fake as BrightnessFake, snapshot_of as brightness_snapshot};
use crate::compositor::caps::{Cap, Caps};
use crate::compositor::fake::Fake;
use crate::compositor::items::{Window, Workspace};
use crate::engine::{Host, HostError, Value};
use crate::fakes::bus::{self as fake_bus, FakeService, PrivateBus};
use crate::fakes::object::FakeObject;
use crate::fakes::server::{FakeServer, Hit, Route};
use crate::icons::apps::AppEntry;
use crate::io::lines::pump;
use crate::location::fake::{Fake as LocationFake, snapshot_of as location_snapshot};
use crate::media::fake::{Fake as MediaFake, snapshot_of as media_snapshot};
use crate::network::fake::{Fake as NetworkFake, snapshot_of as network_snapshot};
use crate::power::fake::{Fake as PowerFake, snapshot_of as power_snapshot};
use crate::sensors::fake::{Fake as SensorsFake, snapshot_of as sensors_snapshot};
use crate::services::{
    AudioService, BatteryService, BluetoothService, BrightnessService, LocationService,
    MediaService, NetworkService, PowerService, SensorsService, SystemService, TrayService,
};
use crate::system::fake::{Fake as SystemFake, snapshot_of as system_snapshot};
use crate::tray::fake::Fake as TrayFake;

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    host_testing::register(host, weak, Rc::new(TestHost::default()));
}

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

/// All test-only state for one runtime; drops when the runtime's host functions drop.
#[derive(Default)]
struct TestHost {
    folders: RefCell<Vec<tempfile::TempDir>>,
    styles: RefCell<Option<Styles>>,
    compositor: Rc<Fake>,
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
    http_server: RefCell<Option<Rc<FakeServer>>>,
    dbus: Rc<RefCell<Option<Running>>>,
}

impl TestHost {
    fn http(&self) -> Result<Rc<FakeServer>, HostError> {
        let mut slot = self.http_server.borrow_mut();
        if slot.is_none() {
            *slot = Some(Rc::new(FakeServer::start()?));
        }
        slot.clone().ok_or_else(|| HostError::failed("no server"))
    }

    fn dbus_service(&self) -> Result<Rc<FakeService>, HostError> {
        self.dbus
            .borrow()
            .as_ref()
            .map(|r| r.service.clone())
            .ok_or_else(|| HostError::failed("no service"))
    }

    fn with_dbus_object(
        &self,
        path: &str,
        f: impl FnOnce(&FakeObject) -> Result<Value, HostError>,
    ) -> Result<Value, HostError> {
        let running = self.dbus.borrow();
        let r = running.as_ref().ok_or_else(|| HostError::failed("no service"))?;
        let objects = r.objects.borrow();
        f(objects.get(path).ok_or_else(|| HostError::failed("no object there"))?)
    }
}

impl host_testing::Handlers for TestHost {
    fn temp_dir(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        let dir = tempfile::Builder::new()
            .prefix("lunebar-test-")
            .tempdir()
            .map_err(|e| HostError::failed(e.to_string()))?;
        let path = dir.path().to_string_lossy().into_owned();
        self.folders.borrow_mut().push(dir);
        Ok(path.into())
    }

    fn write_file(&self, _: &Rc<Bridge>, path: String, text: String) -> Result<Value, HostError> {
        std::fs::write(path, text).map_err(|e| HostError::failed(e.to_string()))?;
        Ok(Value::Null)
    }

    fn remove_file(&self, _: &Rc<Bridge>, path: String) -> Result<Value, HostError> {
        std::fs::remove_file(path).map_err(|e| HostError::failed(e.to_string()))?;
        Ok(Value::Null)
    }

    fn read_text(&self, _: &Rc<Bridge>, path: String) -> Result<Value, HostError> {
        Ok(std::fs::read_to_string(path).ok().into())
    }

    fn ipc_call(
        &self,
        b: &Rc<Bridge>,
        name: String,
        args: &[Value],
        _: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        let call = b.ipc_call(IpcKind::Handler, &name, args.to_vec());
        Ok(Box::pin(async move { call.await.map_err(HostError::failed) }))
    }

    fn ipc_run(
        &self,
        b: &Rc<Bridge>,
        command: String,
        args: &[Value],
        _: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        let call = b.ipc_call(IpcKind::Command, &command, args.to_vec());
        Ok(Box::pin(async move { call.await.map_err(HostError::failed) }))
    }

    fn ipc_names(&self, b: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(Value::Array(b.ipc_names().into_iter().map(Value::from).collect()))
    }

    fn fake_compositor(&self, b: &Rc<Bridge>, state: &Value) -> Result<Value, HostError> {
        let caps = state
            .strings("caps")
            .iter()
            .map(|n| Cap::from_name(n).ok_or_else(|| HostError::invalid(format!("no cap {n}"))))
            .collect::<Result<Vec<_>, _>>()?;
        let workspaces = state.get("workspaces").items().iter().map(workspace).collect();
        let windows = state.get("windows").items().iter().map(window).collect();
        b.options.services.compositor().fake(
            self.compositor.clone(),
            Caps::of(&caps),
            workspaces,
            windows,
        );
        Ok(Value::Null)
    }

    fn compositor_commands(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(debug_texts(&self.compositor.take_commands()))
    }

    fn test_window(
        &self,
        b: &Rc<Bridge>,
        widget: u32,
        width: Option<u32>,
        height: Option<u32>,
    ) -> Result<Value, HostError> {
        let window = gtk::Window::new();
        window.init_layer_shell();
        window.set_anchor(Edge::Top, true);
        if let Some(w) = width {
            let h = height.ok_or_else(|| {
                HostError::invalid("argument 3: expected a whole number, got null")
            })?;
            let size = |v: u32| i32::try_from(v).map_err(|e| HostError::invalid(e.to_string()));
            window.set_default_size(size(w)?, size(h)?);
        }
        window.set_child(Some(&b.widget(widget)?));
        window.present();
        Ok(b.handles.insert(Handle::new(Widget(window.upcast()))).into())
    }

    fn load_styles(&self, _: &Rc<Bridge>, config_dir: String) -> Result<Value, HostError> {
        let display =
            gtk::gdk::Display::default().ok_or_else(|| HostError::failed("no display"))?;
        let dir = std::path::PathBuf::from(config_dir);
        let errors = Rc::new(RefCell::new(Vec::new()));
        let sink = errors.clone();
        // The old sheets come off the display before the new ones go on.
        *self.styles.borrow_mut() = None;
        *self.styles.borrow_mut() =
            Some(Styles::new(&display, &dir, move |e| *sink.borrow_mut() = e.to_vec()));
        Ok(Value::Array(errors.borrow().iter().cloned().map(Value::from).collect()))
    }

    fn minimum_width(&self, b: &Rc<Bridge>, widget: u32) -> Result<Value, HostError> {
        let (minimum, ..) = b.widget(widget)?.measure(gtk::Orientation::Horizontal, -1);
        Ok(i64::from(minimum).into())
    }

    fn keyboard_mode(&self, b: &Rc<Bridge>, widget: u32) -> Result<Value, HostError> {
        let widget = b.widget(widget)?;
        let popover = widget.ancestor(gtk::Popover::static_type());
        let root = popover.and_then(|p| p.parent()).unwrap_or(widget).root();
        let window = root.and_downcast::<gtk::Window>().filter(|w| w.is_layer_window());
        Ok(window.map_or(Value::Null, |w| super::entries::mode_name(&w).into()))
    }

    fn fake_apps(&self, b: &Rc<Bridge>, apps: &Value) -> Result<Value, HostError> {
        b.options.services.apps().fake(apps.items().iter().map(app).collect());
        Ok(Value::Null)
    }

    fn icon_shown(&self, b: &Rc<Bridge>, image: u32) -> Result<Value, HostError> {
        let image = b.widget(image)?.downcast::<gtk::Image>().ok();
        Ok(image.as_ref().map_or(Value::Null, icon_shown))
    }

    fn picture_shown(&self, b: &Rc<Bridge>, picture: u32) -> Result<Value, HostError> {
        let picture = b.widget(picture)?.downcast::<gtk::Picture>().ok();
        let width = picture.and_then(|p| p.paintable()).map(|p| p.intrinsic_width());
        Ok(width.map_or(Value::Null, |w| i64::from(w).into()))
    }

    fn icon_theme_has(&self, _: &Rc<Bridge>, name: String) -> Result<Value, HostError> {
        let display =
            gtk::gdk::Display::default().ok_or_else(|| HostError::failed("no display"))?;
        Ok(gtk::IconTheme::for_display(&display).has_icon(&name).into())
    }

    fn serve(&self, _: &Rc<Bridge>, path: String, events: Events) -> Result<Handle, HostError> {
        Ok(Handle::new(TestServer::listen(&path, events.to("line"))?))
    }

    fn server_send(&self, b: &Rc<Bridge>, server: u32, text: String) -> Result<Value, HostError> {
        with_server(b, server, |s| s.send(&text))
    }

    fn server_drop(&self, b: &Rc<Bridge>, server: u32) -> Result<Value, HostError> {
        with_server(b, server, TestServer::drop_client)
    }

    fn fake_audio(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.audio.set(
            b,
            |f| f.set(snapshot_of(snapshot)),
            |b, f| b.options.services.typed::<AudioService>("audio").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn audio_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(debug_texts(&self.audio.fake.take_requests()))
    }

    fn audio_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        let f = self.audio.fake.following();
        Ok(Value::object([("devices", f.devices.into()), ("streams", f.streams.into())]))
    }

    fn fake_battery(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.battery.set(
            b,
            |f| f.set(battery_snapshot(snapshot)),
            |b, f| b.options.services.typed::<BatteryService>("battery").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn battery_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.battery.fake.following().into())
    }

    fn fake_location(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.location.set(
            b,
            |f| f.set(location_snapshot(snapshot)),
            |b, f| b.options.services.typed::<LocationService>("location").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn location_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.location.fake.following().into())
    }

    fn fake_brightness(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.brightness.set(
            b,
            |f| f.set(brightness_snapshot(snapshot)),
            |b, f| b.options.services.typed::<BrightnessService>("brightness").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn fake_brightness_on_follow(
        &self,
        _: &Rc<Bridge>,
        snapshot: &Value,
    ) -> Result<Value, HostError> {
        self.brightness.fake.set_on_follow(brightness_snapshot(snapshot));
        Ok(Value::Null)
    }

    fn brightness_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        let pair = |(id, level): (String, u32)| Value::Array(vec![id.into(), level.into()]);
        Ok(Value::Array(self.brightness.fake.take_requests().into_iter().map(pair).collect()))
    }

    fn brightness_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        let f = self.brightness.fake.following();
        Ok(Value::object([("levels", f.levels.into()), ("live", f.live.into())]))
    }

    fn fake_sensors(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.sensors.set(
            b,
            |f| f.set(sensors_snapshot(snapshot)),
            |b, f| b.options.services.typed::<SensorsService>("sensors").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn sensors_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.sensors.fake.following().into())
    }

    fn fake_system(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.system.set(
            b,
            |f| f.set(system_snapshot(snapshot)),
            |b, f| b.options.services.typed::<SystemService>("system").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn system_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        let f = self.system.fake.following();
        Ok(Value::object([
            ("totals", f.totals.into()),
            ("details", f.details.into()),
            ("processes", f.processes.into()),
        ]))
    }

    fn fake_media(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.media.set(
            b,
            |f| f.set(media_snapshot(snapshot)),
            |b, f| b.options.services.typed::<MediaService>("media").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn media_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(debug_texts(&self.media.fake.take_requests()))
    }

    fn media_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        let f = self.media.fake.following();
        Ok(Value::object([("players", f.players.into()), ("position", f.position.into())]))
    }

    fn fake_power(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.power.set(
            b,
            |f| f.set(power_snapshot(snapshot)),
            |b, f| b.options.services.typed::<PowerService>("power").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn power_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(Value::Array(self.power.fake.take_requests().into_iter().map(Value::from).collect()))
    }

    fn fake_network(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.network.set(
            b,
            |f| f.set(network_snapshot(snapshot)),
            |b, f| b.options.services.typed::<NetworkService>("network").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn network_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(debug_texts(&self.network.fake.take_requests()))
    }

    fn network_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        let f = self.network.fake.following();
        Ok(Value::object([
            ("state", f.state.into()),
            ("networks", f.networks.into()),
            ("rates", f.rates.into()),
        ]))
    }

    fn fake_bluetooth(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.bluetooth.set(
            b,
            |f| f.set(bluetooth_snapshot(snapshot)),
            |b, f| b.options.services.typed::<BluetoothService>("bluetooth").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn bluetooth_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(debug_texts(&self.bluetooth.fake.take_requests()))
    }

    fn bluetooth_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        let f = self.bluetooth.fake.following();
        Ok(Value::object([("devices", f.devices.into()), ("discovery", f.discovery.into())]))
    }

    fn fake_tray(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.tray.set(
            b,
            |f| f.set(snapshot),
            |b, f| b.options.services.typed::<TrayService>("tray").use_backend(f),
        );
        Ok(Value::Null)
    }

    fn tray_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(debug_texts(&self.tray.fake.take_requests()))
    }

    fn tray_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.tray.fake.following().into())
    }

    fn http_server(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.http()?.url().into())
    }

    fn http_route(&self, _: &Rc<Bridge>, path: String, route: &Value) -> Result<Value, HostError> {
        let headers = route.get("headers").string_pairs().unwrap_or_default();
        let status = route.get("status").as_i64().and_then(|s| u32::try_from(s).ok());
        let body = route.string("body").unwrap_or_default();
        self.http()?.route(&path, Route { status: status.unwrap_or(200), headers, body });
        Ok(Value::Null)
    }

    fn http_hits(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(Value::Array(self.http()?.hits().iter().map(hit).collect()))
    }

    fn ws_push(&self, _: &Rc<Bridge>, text: String) -> Result<Value, HostError> {
        self.http()?.push(&text);
        Ok(Value::Null)
    }

    fn ws_close(&self, _: &Rc<Bridge>, code: u32) -> Result<Value, HostError> {
        let code = u16::try_from(code).map_err(|_| HostError::invalid("a close code"))?;
        self.http()?.close_sockets(code);
        Ok(Value::Null)
    }

    fn dbus_service(
        &self,
        b: &Rc<Bridge>,
        _: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        let bus = PrivateBus::start().ok_or_else(|| HostError::failed("can't run dbus-daemon"))?;
        let (weak, running) = (Rc::downgrade(b), self.dbus.clone());
        Ok(Box::pin(async move {
            let (server, client) = (bus.connect().await?, bus.connect().await?);
            let service = Rc::new(FakeService::start(&server)?);
            weak.upgrade().ok_or_else(HostError::cancelled)?.buses.use_private(client);
            let objects = RefCell::default();
            running.replace(Some(Running { service, server, objects, _bus: bus }));
            let names = [
                ("name", fake_bus::NAME),
                ("path", fake_bus::PATH),
                ("manager", fake_bus::MANAGER_PATH),
            ];
            Ok(Value::object(names.map(|(k, v)| (k, Value::from(v)))))
        }))
    }

    fn dbus_own(&self, _: &Rc<Bridge>, owned: bool) -> Result<Value, HostError> {
        self.dbus_service()?.own_name(owned);
        Ok(Value::Null)
    }

    fn dbus_count(&self, _: &Rc<Bridge>, count: u32) -> Result<Value, HostError> {
        self.dbus_service()?.set_count(count);
        Ok(Value::Null)
    }

    fn dbus_server(&self, _: &Rc<Bridge>, name: String) -> Result<Value, HostError> {
        self.dbus_service()?.set_server(&name);
        Ok(Value::Null)
    }

    fn dbus_object(&self, _: &Rc<Bridge>, path: String, xml: String) -> Result<Value, HostError> {
        let running = self.dbus.borrow();
        let r = running.as_ref().ok_or_else(|| HostError::failed("no service"))?;
        let object = FakeObject::start(&r.server, &path, &xml)?;
        r.objects.borrow_mut().remove(&path);
        r.objects.borrow_mut().insert(path, object);
        Ok(Value::Null)
    }

    fn dbus_reply(
        &self,
        _: &Rc<Bridge>,
        path: String,
        method: String,
        text: String,
    ) -> Result<Value, HostError> {
        self.with_dbus_object(&path, |o| Ok(o.reply(&method, &text).map(|()| Value::Null)?))
    }

    fn dbus_property(
        &self,
        _: &Rc<Bridge>,
        path: String,
        name: String,
        text: String,
        invalidate: bool,
    ) -> Result<Value, HostError> {
        self.with_dbus_object(&path, |o| {
            Ok(o.set_property(&name, &text, invalidate).map(|()| Value::Null)?)
        })
    }

    fn dbus_calls(&self, _: &Rc<Bridge>, path: String) -> Result<Value, HostError> {
        self.with_dbus_object(&path, |o| Ok(Value::from(o.calls())))
    }
}

// Each item as Rust debug text.
fn debug_texts(items: &[impl std::fmt::Debug]) -> Value {
    Value::Array(items.iter().map(|i| format!("{i:?}").into()).collect())
}

/// The private bus while `dbus_service` runs: its service, the connection it serves on, and the
/// scripted objects by path.
struct Running {
    service: Rc<FakeService>,
    server: gio::DBusConnection,
    objects: RefCell<HashMap<String, FakeObject>>,
    _bus: PrivateBus,
}

fn hit(hit: &Hit) -> Value {
    let headers = hit.headers.iter().map(|(n, v)| (n.clone(), Value::from(v.as_str())));
    Value::object([
        ("method", hit.method.as_str().into()),
        ("path", hit.path.as_str().into()),
        ("query", hit.query.as_str().into()),
        ("headers", Value::object(headers)),
        ("body", hit.body.as_str().into()),
    ])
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

fn app(v: &Value) -> AppEntry {
    let action =
        |a: &Value| (a.string("id").unwrap_or_default(), a.string("name").unwrap_or_default());
    AppEntry {
        id: v.string("id").unwrap_or_default(),
        name: v.string("name").unwrap_or_default(),
        icon: v.string("icon"),
        wm_class: v.string("wm_class"),
        actions: v.get("actions").items().iter().map(action).collect(),
    }
}

// `{ kind: 'icon_name', value: 'firefox' }`, `'file'` with a path, `'glyph'` with the paintable's
// type, or `'empty'`.
fn icon_shown(image: &gtk::Image) -> Value {
    let (kind, value): (&str, Value) = match image.storage_type() {
        gtk::ImageType::IconName => ("icon_name", image.icon_name().map(|n| n.to_string()).into()),
        gtk::ImageType::Gicon => {
            let path = image
                .gicon()
                .and_downcast::<gio::FileIcon>()
                .and_then(|i| i.file().path())
                .map(|p| p.to_string_lossy().into_owned());
            ("file", path.into())
        }
        gtk::ImageType::Paintable => {
            ("glyph", image.paintable().map(|p| p.type_().name().to_owned()).into())
        }
        _ => ("empty", Value::Null),
    };
    Value::object([("kind", kind.into()), ("value", value)])
}

fn with_server(b: &Bridge, id: u32, f: impl FnOnce(&TestServer)) -> Result<Value, HostError> {
    b.handles.with(id, f).ok_or_else(|| HostError::invalid("no such server"))?;
    Ok(Value::Null)
}

/// Accepts clients on a Unix socket; each line one sends is delivered as `line`.
struct TestServer {
    service: gio::SocketService,
    client: Rc<RefCell<Option<gio::SocketConnection>>>,
}

impl TestServer {
    fn listen(path: &str, on_line: impl Fn(String) + 'static) -> Result<Self, HostError> {
        let on_line = Rc::new(on_line);
        let service = gio::SocketService::new();
        let address = gio::UnixSocketAddress::new(Path::new(path));
        service.add_address(
            &address,
            gio::SocketType::Stream,
            gio::SocketProtocol::Default,
            None::<&glib::Object>,
        )?;
        let client = Rc::new(RefCell::new(None));
        let current = client.clone();
        service.connect_incoming(move |_, connection, _| {
            *current.borrow_mut() = Some(connection.clone());
            let on_line = on_line.clone();
            let input = connection.input_stream();
            glib::spawn_future_local(async move {
                let _ = pump(input, |batch| {
                    batch.split('\n').map(String::from).for_each(|l| on_line(l))
                })
                .await;
            });
            // Handled: GIO doesn't offer it to other handlers.
            true
        });
        service.start();
        Ok(Self { service, client })
    }

    fn send(&self, text: &str) {
        if let Some(c) = &*self.client.borrow() {
            let _ = c.output_stream().write_all(text.as_bytes(), gio::Cancellable::NONE);
        }
    }

    fn drop_client(&self) {
        if let Some(c) = self.client.borrow_mut().take() {
            let _ = c.close(gio::Cancellable::NONE);
        }
    }
}

impl Drop for TestServer {
    fn drop(&mut self) {
        self.drop_client();
        self.service.stop();
        self.service.close();
    }
}

impl super::handles::Resource for TestServer {
    const KIND: &'static str = "test";
}
