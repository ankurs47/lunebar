// Host functions for JS tests only (`lunebar --test`): files in a temp folder, IPC inspection,
// fake services, D-Bus and HTTP/socket servers, and GTK test helpers. Never installed for a config.
mod dbus;
mod http;
mod services;
mod ui;

use std::cell::RefCell;
use std::rc::{Rc, Weak};

use gtk::gio;

use crate::bridge::bindings::{HostFuture, testing as host_testing};
use crate::bridge::{Bridge, Events, Handle, IpcKind};
use crate::engine::Host;
use crate::value::{HostError, Value};

pub(crate) fn register(host: &Host, weak: &Weak<Bridge>) {
    host_testing::register(host, weak, Rc::new(TestHost::default()));
}

/// All test-only state for one runtime; drops when the runtime's host functions drop.
#[derive(Default)]
struct TestHost {
    folders: RefCell<Vec<tempfile::TempDir>>,
    ui: ui::Ui,
    services: services::Fakes,
    http: http::Http,
    dbus: dbus::FakeBus,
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
        self.services.fake_compositor(b, state)
    }

    fn compositor_commands(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.compositor_commands())
    }

    fn test_window(
        &self,
        b: &Rc<Bridge>,
        widget: u32,
        width: Option<u32>,
        height: Option<u32>,
    ) -> Result<Value, HostError> {
        ui::test_window(b, widget, width, height)
    }

    fn load_styles(&self, _: &Rc<Bridge>, config_dir: String) -> Result<Value, HostError> {
        self.ui.load_styles(config_dir)
    }

    fn minimum_width(&self, b: &Rc<Bridge>, widget: u32) -> Result<Value, HostError> {
        ui::minimum_width(b, widget)
    }

    fn keyboard_mode(&self, b: &Rc<Bridge>, widget: u32) -> Result<Value, HostError> {
        ui::keyboard_mode(b, widget)
    }

    fn fake_apps(&self, b: &Rc<Bridge>, apps: &Value) -> Result<Value, HostError> {
        ui::fake_apps(b, apps)
    }

    fn icon_shown(&self, b: &Rc<Bridge>, image: u32) -> Result<Value, HostError> {
        ui::icon_shown(b, image)
    }

    fn picture_shown(&self, b: &Rc<Bridge>, picture: u32) -> Result<Value, HostError> {
        ui::picture_shown(b, picture)
    }

    fn icon_theme_has(&self, _: &Rc<Bridge>, name: String) -> Result<Value, HostError> {
        ui::icon_theme_has(&name)
    }

    fn serve(&self, _: &Rc<Bridge>, path: String, events: Events) -> Result<Handle, HostError> {
        http::serve(&path, events)
    }

    fn server_send(&self, b: &Rc<Bridge>, server: u32, text: String) -> Result<Value, HostError> {
        http::server_send(b, server, &text)
    }

    fn server_drop(&self, b: &Rc<Bridge>, server: u32) -> Result<Value, HostError> {
        http::server_drop(b, server)
    }

    fn fake_audio(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_audio(b, snapshot)
    }

    fn audio_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.audio_requests())
    }

    fn audio_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.audio_following())
    }

    fn fake_battery(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_battery(b, snapshot)
    }

    fn battery_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.battery_following())
    }

    fn fake_location(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_location(b, snapshot)
    }

    fn location_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.location_following())
    }

    fn fake_brightness(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_brightness(b, snapshot)
    }

    fn fake_brightness_on_follow(
        &self,
        _: &Rc<Bridge>,
        snapshot: &Value,
    ) -> Result<Value, HostError> {
        self.services.fake_brightness_on_follow(snapshot)
    }

    fn brightness_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.brightness_requests())
    }

    fn brightness_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.brightness_following())
    }

    fn fake_sensors(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_sensors(b, snapshot)
    }

    fn sensors_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.sensors_following())
    }

    fn fake_system(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_system(b, snapshot)
    }

    fn system_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.system_following())
    }

    fn fake_media(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_media(b, snapshot)
    }

    fn media_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.media_requests())
    }

    fn media_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.media_following())
    }

    fn fake_power(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_power(b, snapshot)
    }

    fn power_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.power_requests())
    }

    fn fake_network(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_network(b, snapshot)
    }

    fn network_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.network_requests())
    }

    fn network_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.network_following())
    }

    fn fake_bluetooth(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_bluetooth(b, snapshot)
    }

    fn bluetooth_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.bluetooth_requests())
    }

    fn bluetooth_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.bluetooth_following())
    }

    fn fake_tray(&self, b: &Rc<Bridge>, snapshot: &Value) -> Result<Value, HostError> {
        self.services.fake_tray(b, snapshot)
    }

    fn tray_requests(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.tray_requests())
    }

    fn tray_following(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(self.services.tray_following())
    }

    fn http_server(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        self.http.server_url()
    }

    fn http_route(&self, _: &Rc<Bridge>, path: String, route: &Value) -> Result<Value, HostError> {
        self.http.route(&path, route)
    }

    fn http_hits(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        self.http.hits()
    }

    fn ws_push(&self, _: &Rc<Bridge>, text: String) -> Result<Value, HostError> {
        self.http.ws_push(&text)
    }

    fn ws_close(&self, _: &Rc<Bridge>, code: u32) -> Result<Value, HostError> {
        self.http.ws_close(code)
    }

    fn dbus_service(
        &self,
        b: &Rc<Bridge>,
        _: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        self.dbus.start(b)
    }

    fn dbus_own(&self, _: &Rc<Bridge>, owned: bool) -> Result<Value, HostError> {
        self.dbus.own(owned)
    }

    fn dbus_count(&self, _: &Rc<Bridge>, count: u32) -> Result<Value, HostError> {
        self.dbus.count(count)
    }

    fn dbus_server(&self, _: &Rc<Bridge>, name: String) -> Result<Value, HostError> {
        self.dbus.server(&name)
    }

    fn dbus_object(&self, _: &Rc<Bridge>, path: String, xml: String) -> Result<Value, HostError> {
        self.dbus.object(path, &xml)
    }

    fn dbus_reply(
        &self,
        _: &Rc<Bridge>,
        path: String,
        method: String,
        text: String,
    ) -> Result<Value, HostError> {
        self.dbus.reply(&path, &method, &text)
    }

    fn dbus_property(
        &self,
        _: &Rc<Bridge>,
        path: String,
        name: String,
        text: String,
        invalidate: bool,
    ) -> Result<Value, HostError> {
        self.dbus.property(&path, &name, &text, invalidate)
    }

    fn dbus_calls(&self, _: &Rc<Bridge>, path: String) -> Result<Value, HostError> {
        self.dbus.calls(&path)
    }
}
