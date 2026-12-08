// Host functions for JS tests only (`lunebar --test`): files in a temp folder, a Unix socket
// server to test clients against and a fake compositor. Never installed for a config.
use std::cell::RefCell;
use std::path::Path;
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::prelude::*;
use gtk::{gio, glib};
use gtk4_layer_shell::{Edge, LayerShell};

use super::{Bridge, Handle, add};
use crate::audio::fake::{Fake as AudioFake, snapshot_of};
use crate::battery::fake::{Fake as BatteryFake, snapshot_of as battery_snapshot};
use crate::compositor::caps::{Cap, Caps};
use crate::compositor::fake::Fake;
use crate::compositor::items::{Window, Workspace};
use crate::engine::{Delivery, Host, HostError, Value};
use crate::host::fake_bus::{self, FakeService, PrivateBus};
use crate::host::fake_server::{FakeServer, Hit, Route};
use crate::host::lines::pump;
use crate::icons::apps::AppEntry;
use crate::network::fake::{Fake as NetworkFake, snapshot_of as network_snapshot};
use crate::power::fake::{Fake as PowerFake, snapshot_of as power_snapshot};
use crate::tray::fake::Fake as TrayFake;

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    // The folders live as long as the runtime: removed when its host functions are dropped.
    let folders = RefCell::new(Vec::new());
    host.add("temp_dir", move |_| {
        let dir = tempfile::Builder::new()
            .prefix("lunebar-test-")
            .tempdir()
            .map_err(|e| HostError::failed(e.to_string()))?;
        let path = dir.path().to_string_lossy().into_owned();
        folders.borrow_mut().push(dir);
        Ok(path.into())
    });
    host.add("write_file", |args| {
        std::fs::write(args.string(0)?, args.string(1)?)
            .map_err(|e| HostError::failed(e.to_string()))?;
        Ok(Value::Null)
    });
    host.add("remove_file", |args| {
        std::fs::remove_file(args.string(0)?).map_err(|e| HostError::failed(e.to_string()))?;
        Ok(Value::Null)
    });
    register_http_server(host);
    register_dbus_service(host, weak);
    // ipc_call(name, args, callback): what `lunebar msg call name ...args` would get, as `ok` with
    // the handler's answer or `err` with the message.
    add(host, weak, "ipc_call", |b, args| {
        let Value::Array(call_args) = args.get(1).clone() else {
            return Err(HostError::invalid("ipc_call: the arguments as a list"));
        };
        let call = b.ipc_call(&args.string(0)?, call_args);
        b.spawn_call(args.u32(2)?, 0, async move { call.await.map_err(HostError::failed) });
        Ok(Value::Null)
    });
    // ipc_run(command, args, callback): as ipc_call, for `lunebar msg <command> ...args`.
    add(host, weak, "ipc_run", |b, args| {
        let Value::Array(command_args) = args.get(1).clone() else {
            return Err(HostError::invalid("ipc_run: the arguments as a list"));
        };
        let run = b.ipc_command(&args.string(0)?, command_args);
        b.spawn_call(args.u32(2)?, 0, async move { run.await.map_err(HostError::failed) });
        Ok(Value::Null)
    });
    // ipc_names(): the registered handlers' names.
    add(host, weak, "ipc_names", |b, _| {
        Ok(Value::Array(b.ipc_names().into_iter().map(Value::from).collect()))
    });
    // fake_compositor({ caps, workspaces, windows }): the compositor as if a backend sent these;
    // `caps` is a list of names. Call before importing 'lunebar', which reads `bar.caps` once.
    let fake = Rc::new(Fake::default());
    let faked = fake.clone();
    add(host, weak, "fake_compositor", move |b, args| {
        let state = args.get(0);
        let caps = names(state.get("caps"))
            .iter()
            .map(|n| Cap::from_name(n).ok_or_else(|| HostError::invalid(format!("no cap {n}"))))
            .collect::<Result<Vec<_>, _>>()?;
        let workspaces = list(state.get("workspaces")).iter().map(workspace).collect();
        let windows = list(state.get("windows")).iter().map(window).collect();
        b.options.services.compositor().fake(faked.clone(), Caps::of(&caps), workspaces, windows);
        Ok(Value::Null)
    });
    // compositor_commands(): the commands run since the last call, as Rust debug text.
    host.add("compositor_commands", move |_| {
        Ok(Value::Array(fake.take_commands().iter().map(|c| format!("{c:?}").into()).collect()))
    });
    // fake_audio(snapshot): the audio server as if it sent this (audio::fake::snapshot_of); the
    // first call puts the fake in place of libpulse.
    let audio = Rc::new(AudioFake::default());
    let faked = audio.clone();
    let installed = std::cell::Cell::new(false);
    add(host, weak, "fake_audio", move |b, args| {
        faked.set(snapshot_of(args.get(0)));
        if !installed.replace(true) {
            b.options.services.audio().use_backend(faked.clone());
        }
        Ok(Value::Null)
    });
    // audio_requests(): the requests sent since the last call, as Rust debug text; and what the
    // backend follows, `{ devices, streams }`.
    let requests = audio.clone();
    host.add("audio_requests", move |_| {
        Ok(Value::Array(requests.take_requests().iter().map(|r| format!("{r:?}").into()).collect()))
    });
    host.add("audio_following", move |_| {
        let f = audio.following();
        Ok(Value::object([("devices", f.devices.into()), ("streams", f.streams.into())]))
    });
    // fake_battery({ on_battery, display, devices }) and fake_power({ logind, profile, profiles,
    // degraded }): UPower and the power daemons as if they sent these; the first call of each puts
    // its fake in place of D-Bus.
    let battery = Rc::new(BatteryFake::default());
    let faked = battery.clone();
    let installed = std::cell::Cell::new(false);
    add(host, weak, "fake_battery", move |b, args| {
        faked.set(battery_snapshot(args.get(0)));
        if !installed.replace(true) {
            b.options.services.battery().use_backend(faked.clone());
        }
        Ok(Value::Null)
    });
    host.add("battery_following", move |_| Ok(battery.following().into()));
    let power = Rc::new(PowerFake::default());
    let faked = power.clone();
    let installed = std::cell::Cell::new(false);
    add(host, weak, "fake_power", move |b, args| {
        faked.set(power_snapshot(args.get(0)));
        if !installed.replace(true) {
            b.options.services.power().use_backend(faked.clone());
        }
        Ok(Value::Null)
    });
    // power_requests(): the profiles asked for since the last call.
    host.add("power_requests", move |_| {
        Ok(Value::Array(power.take_requests().into_iter().map(Value::from).collect()))
    });
    // fake_network(snapshot): NetworkManager as if it sent this (network::fake::snapshot_of); the
    // first call puts the fake in place of D-Bus. network_requests(): the requests since the last
    // call, as Rust debug text; network_following(): `{ state, networks, rates }`.
    let network = Rc::new(NetworkFake::default());
    let faked = network.clone();
    let installed = std::cell::Cell::new(false);
    add(host, weak, "fake_network", move |b, args| {
        faked.set(network_snapshot(args.get(0)));
        if !installed.replace(true) {
            b.options.services.network().use_backend(faked.clone());
        }
        Ok(Value::Null)
    });
    let requests = network.clone();
    host.add("network_requests", move |_| {
        Ok(Value::Array(requests.take_requests().iter().map(|r| format!("{r:?}").into()).collect()))
    });
    host.add("network_following", move |_| {
        let f = network.following();
        Ok(Value::object([
            ("state", f.state.into()),
            ("networks", f.networks.into()),
            ("rates", f.rates.into()),
        ]))
    });
    // fake_tray({ available, items, menus }): the apps as if they sent these (tray::fake); the
    // first call puts the fake in place of D-Bus. tray_requests(): the requests since the last
    // call, as Rust debug text.
    let tray = Rc::new(TrayFake::default());
    let faked = tray.clone();
    let installed = std::cell::Cell::new(false);
    add(host, weak, "fake_tray", move |b, args| {
        faked.set(args.get(0));
        if !installed.replace(true) {
            b.options.services.use_tray(faked.clone());
        }
        Ok(Value::Null)
    });
    host.add("tray_requests", move |_| {
        Ok(Value::Array(tray.take_requests().iter().map(|r| format!("{r:?}").into()).collect()))
    });
    // test_window(widget): a layer-shell window along the top edge showing `widget`, as a bar
    // would, for widgets that need to be shown (a dropdown's anchor); freeing it closes the window.
    // Not a toplevel: headless Sway never configures a popup on one, and GTK waits for that.
    add(host, weak, "test_window", |b, args| {
        let window = gtk::Window::new();
        window.init_layer_shell();
        window.set_anchor(Edge::Top, true);
        window.set_child(Some(&b.widget(args.u32(0)?)?));
        window.present();
        Ok(b.handles.insert(Handle::Widget(window.upcast())).into())
    });
    // fake_apps([{ id, name, icon, wm_class, actions: [{ id, name }] }]): the installed apps.
    add(host, weak, "fake_apps", |b, args| {
        b.options.services.apps().fake(list(args.get(0)).iter().map(app).collect());
        Ok(Value::Null)
    });
    // icon_shown(image): what a GtkImage shows, as `{ kind, value }`, for icon tests.
    add(host, weak, "icon_shown", |b, args| {
        let image = b.widget(args.u32(0)?)?.downcast::<gtk::Image>().ok();
        Ok(image.as_ref().map_or(Value::Null, icon_shown))
    });
    host.add("icon_theme_has", |args| {
        let display =
            gtk::gdk::Display::default().ok_or_else(|| HostError::failed("no display"))?;
        Ok(gtk::IconTheme::for_display(&display).has_icon(&args.string(0)?).into())
    });
    host.add("path_exists", |args| Ok(Path::new(&args.string(0)?).exists().into()));
    add(host, weak, "serve", |b, args| {
        let server = TestServer::listen(&args.string(0)?, Rc::downgrade(b), args.u32(1)?)?;
        Ok(b.handles.insert(Handle::Test(Box::new(server))).into())
    });
    add(host, weak, "server_send", |b, args| {
        let text = args.string(1)?;
        with_server(b, args.u32(0)?, |s| s.send(&text))
    });
    add(host, weak, "server_drop", |b, args| with_server(b, args.u32(0)?, TestServer::drop_client));
}

// http_server(): the URL of a local server, started on first use; http_route(path, { status,
// headers, body }) sets what a path answers (404 until then); http_hits(): each request so far,
// `{ method, path, query, headers, body }`. Its WebSocket path `/ws` echoes each message;
// ws_push(text) sends one to every connection, ws_close(code) closes them.
fn register_http_server(host: &Host) {
    let server: Rc<RefCell<Option<Rc<FakeServer>>>> = Rc::default();
    let started = move || -> Result<Rc<FakeServer>, HostError> {
        let mut slot = server.borrow_mut();
        if slot.is_none() {
            *slot = Some(Rc::new(FakeServer::start()?));
        }
        slot.clone().ok_or_else(|| HostError::failed("no server"))
    };
    let (for_routes, for_hits) = (started.clone(), started.clone());
    let (for_push, for_close) = (started.clone(), started.clone());
    host.add("http_server", move |_| Ok(started()?.url().into()));
    host.add("http_route", move |args| {
        let route = args.get(1);
        let headers = match route.get("headers") {
            Value::Object(fields) => fields.iter().filter_map(header_pair).collect(),
            _ => Vec::new(),
        };
        let status = route.get("status").as_i64().and_then(|s| u32::try_from(s).ok());
        let body = string(route, "body").unwrap_or_default();
        for_routes()?
            .route(&args.string(0)?, Route { status: status.unwrap_or(200), headers, body });
        Ok(Value::Null)
    });
    host.add("http_hits", move |_| Ok(Value::Array(for_hits()?.hits().iter().map(hit).collect())));
    host.add("ws_push", move |args| {
        for_push()?.push(&args.string(0)?);
        Ok(Value::Null)
    });
    host.add("ws_close", move |args| {
        let code = u16::try_from(args.u32(0)?).map_err(|_| HostError::invalid("a close code"))?;
        for_close()?.close_sockets(code);
        Ok(Value::Null)
    });
}

// dbus_service(callback): starts a private bus with host::fake_bus's service on it and points
// `bar.dbus`'s system and session buses at it; `ok` with `{ name, path, manager }`. The name isn't
// owned until dbus_own(true); dbus_count(n) sets the service's `Count` as a client would.
fn register_dbus_service(host: &Host, weak: &Weak<Bridge>) {
    type Running = (Rc<FakeService>, PrivateBus);
    let running: Rc<RefCell<Option<Running>>> = Rc::default();
    let service = {
        let running = running.clone();
        move || {
            running
                .borrow()
                .as_ref()
                .map(|(s, _)| s.clone())
                .ok_or_else(|| HostError::failed("no service"))
        }
    };
    let (for_own, for_count) = (service.clone(), service);
    add(host, weak, "dbus_service", move |b, args| {
        let bus = PrivateBus::start().ok_or_else(|| HostError::failed("can't run dbus-daemon"))?;
        let (weak, running) = (Rc::downgrade(b), running.clone());
        b.spawn_call(args.u32(0)?, 0, async move {
            let (server, client) = (bus.connect().await?, bus.connect().await?);
            let service = Rc::new(FakeService::start(&server)?);
            weak.upgrade().ok_or_else(HostError::cancelled)?.buses.use_private(client);
            running.replace(Some((service, bus)));
            let names = [
                ("name", fake_bus::NAME),
                ("path", fake_bus::PATH),
                ("manager", fake_bus::MANAGER_PATH),
            ];
            Ok(Value::object(names.map(|(k, v)| (k, Value::from(v)))))
        });
        Ok(Value::Null)
    });
    host.add("dbus_own", move |args| {
        for_own()?.own_name(args.bool(0)?);
        Ok(Value::Null)
    });
    host.add("dbus_count", move |args| {
        for_count()?.set_count(args.u32(0)?);
        Ok(Value::Null)
    });
}

fn header_pair((name, value): &(String, Value)) -> Option<(String, String)> {
    Some((name.clone(), value.as_str()?.to_owned()))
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

fn list(v: &Value) -> &[Value] {
    match v {
        Value::Array(items) => items,
        _ => &[],
    }
}

fn names(v: &Value) -> Vec<String> {
    list(v).iter().filter_map(Value::as_str).map(str::to_owned).collect()
}

fn string(v: &Value, key: &str) -> Option<String> {
    v.get(key).as_str().map(str::to_owned)
}

fn flag(v: &Value, key: &str) -> bool {
    v.get(key).as_bool().unwrap_or(false)
}

fn workspace(v: &Value) -> Workspace {
    Workspace {
        id: string(v, "id").unwrap_or_default(),
        index: v.get("index").as_i64().and_then(|i| u32::try_from(i).ok()).unwrap_or(1),
        name: string(v, "name"),
        output: string(v, "output"),
        active: flag(v, "active"),
        focused: flag(v, "focused"),
        urgent: flag(v, "urgent"),
    }
}

fn window(v: &Value) -> Window {
    Window {
        id: string(v, "id").unwrap_or_default(),
        title: string(v, "title").unwrap_or_default(),
        app_id: string(v, "app_id").unwrap_or_default(),
        workspace: string(v, "workspace"),
        output: string(v, "output"),
        focused: flag(v, "focused"),
        urgent: flag(v, "urgent"),
        floating: flag(v, "floating"),
        fullscreen: flag(v, "fullscreen"),
        column: v.get("column").as_i64().and_then(|c| u32::try_from(c).ok()),
    }
}

fn app(v: &Value) -> AppEntry {
    let action =
        |a: &Value| (string(a, "id").unwrap_or_default(), string(a, "name").unwrap_or_default());
    AppEntry {
        id: string(v, "id").unwrap_or_default(),
        name: string(v, "name").unwrap_or_default(),
        icon: string(v, "icon"),
        wm_class: string(v, "wm_class"),
        actions: list(v.get("actions")).iter().map(action).collect(),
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
    b.handles.with_test(id, f).ok_or_else(|| HostError::invalid("no such server"))?;
    Ok(Value::Null)
}

/// Accepts clients on a Unix socket; each line one sends is delivered as `line`.
struct TestServer {
    service: gio::SocketService,
    client: Rc<RefCell<Option<gio::SocketConnection>>>,
}

impl TestServer {
    fn listen(path: &str, bridge: Weak<Bridge>, callback: u32) -> Result<Self, HostError> {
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
            let bridge = bridge.clone();
            let input = connection.input_stream();
            glib::spawn_future_local(async move {
                let _ = pump(input, |batch| {
                    let Some(b) = bridge.upgrade() else { return };
                    for line in batch.split('\n') {
                        b.deliver(Delivery::new(callback, "line", line));
                    }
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
