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

use super::guards::Widget;
use super::{Bridge, Handle, IpcKind, add, add_async, add_subscription};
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
use crate::system::fake::{Fake as SystemFake, snapshot_of as system_snapshot};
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
    register_styles(host);
    // ipc_call(name, args): what `lunebar msg call name ...args` would get, as `ok` with the
    // handler's answer or `err` with the message. ipc_run(command, args): the same for
    // `lunebar msg <command> ...args`.
    for (name, kind) in [("ipc_call", IpcKind::Handler), ("ipc_run", IpcKind::Command)] {
        add_async(host, weak, name, move |b, args, _| {
            let call = b.ipc_call(kind, &args.string(0)?, args.list(1)?.to_vec());
            Ok(async move { call.await.map_err(HostError::failed) })
        });
    }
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
        let caps = state
            .strings("caps")
            .iter()
            .map(|n| Cap::from_name(n).ok_or_else(|| HostError::invalid(format!("no cap {n}"))))
            .collect::<Result<Vec<_>, _>>()?;
        let workspaces = state.get("workspaces").items().iter().map(workspace).collect();
        let windows = state.get("windows").items().iter().map(window).collect();
        b.options.services.compositor().fake(faked.clone(), Caps::of(&caps), workspaces, windows);
        Ok(Value::Null)
    });
    // compositor_commands(): the commands run since the last call, as Rust debug text.
    host.add("compositor_commands", move |_| Ok(debug_texts(&fake.take_commands())));
    register_service_fakes(host, weak);
    // test_window(widget, width?, height?): a layer-shell window along the top edge showing `widget`, as a bar
    // would, for widgets that need to be shown (a dropdown's anchor); freeing it closes the window.
    // Not a toplevel: headless Sway never configures a popup on one, and GTK waits for that.
    add(host, weak, "test_window", |b, args| {
        let window = gtk::Window::new();
        window.init_layer_shell();
        window.set_anchor(Edge::Top, true);
        if !args.get(1).is_null() {
            let size =
                |i| i32::try_from(args.u32(i)?).map_err(|e| HostError::invalid(e.to_string()));
            window.set_default_size(size(1)?, size(2)?);
        }
        window.set_child(Some(&b.widget(args.u32(0)?)?));
        window.present();
        Ok(b.handles.insert(Handle::new(Widget(window.upcast()))).into())
    });
    // minimum_width(widget): the least width GTK gives `widget`, which CSS `min-width` raises, for
    // checking which stylesheets are on the display.
    add(host, weak, "minimum_width", |b, args| {
        let (minimum, ..) = b.widget(args.u32(0)?)?.measure(gtk::Orientation::Horizontal, -1);
        Ok(i64::from(minimum).into())
    });
    // keyboard_mode(widget): the keyboard mode of the layer-shell window `widget` is in, or of the
    // one its popover hangs from: `none`, `on_demand` or `exclusive`; null outside one.
    add(host, weak, "keyboard_mode", |b, args| {
        let widget = b.widget(args.u32(0)?)?;
        let popover = widget.ancestor(gtk::Popover::static_type());
        let root = popover.and_then(|p| p.parent()).unwrap_or(widget).root();
        let window = root.and_downcast::<gtk::Window>().filter(|w| w.is_layer_window());
        Ok(window.map_or(Value::Null, |w| super::entries::mode_name(&w).into()))
    });
    // fake_apps([{ id, name, icon, wm_class, actions: [{ id, name }] }]): the installed apps.
    add(host, weak, "fake_apps", |b, args| {
        b.options.services.apps().fake(args.get(0).items().iter().map(app).collect());
        Ok(Value::Null)
    });
    // icon_shown(image): what a GtkImage shows, as `{ kind, value }`, for icon tests.
    add(host, weak, "icon_shown", |b, args| {
        let image = b.widget(args.u32(0)?)?.downcast::<gtk::Image>().ok();
        Ok(image.as_ref().map_or(Value::Null, icon_shown))
    });
    // picture_shown(picture): the width of what a GtkPicture shows, or null when it shows nothing.
    add(host, weak, "picture_shown", |b, args| {
        let picture = b.widget(args.u32(0)?)?.downcast::<gtk::Picture>().ok();
        let width = picture.and_then(|p| p.paintable()).map(|p| p.intrinsic_width());
        Ok(width.map_or(Value::Null, |w| i64::from(w).into()))
    });
    host.add("icon_theme_has", |args| {
        let display =
            gtk::gdk::Display::default().ok_or_else(|| HostError::failed("no display"))?;
        Ok(gtk::IconTheme::for_display(&display).has_icon(&args.string(0)?).into())
    });
    // read_text(path): a small file's text, or null.
    host.add("read_text", |args| Ok(std::fs::read_to_string(args.string(0)?).ok().into()));
    // serve(path): a server; each line a client sends is a `line`.
    add_subscription(host, weak, "serve", |_, args, events| {
        let server = TestServer::listen(&args.string(0)?, events.to("line"))?;
        Ok(Handle::new(server))
    });
    add(host, weak, "server_send", |b, args| {
        let text = args.string(1)?;
        with_server(b, args.u32(0)?, |s| s.send(&text))
    });
    add(host, weak, "server_drop", |b, args| with_server(b, args.u32(0)?, TestServer::drop_client));
}

// load_styles(config_dir): the base stylesheet, the default palette and the folder's `style.css` on
// the display, as a running bar has them, for the docs' screenshots (tools/docs/shots.sh). Returns
// the sheets' parse errors as `file:line: message`. They stay until the next call replaces them or
// the runtime is dropped.
fn register_styles(host: &Host) {
    let styles = RefCell::new(None);
    host.add("load_styles", move |args| {
        let display =
            gtk::gdk::Display::default().ok_or_else(|| HostError::failed("no display"))?;
        let dir = std::path::PathBuf::from(args.string(0)?);
        let errors = Rc::new(RefCell::new(Vec::new()));
        let sink = errors.clone();
        // The old sheets come off the display before the new ones go on.
        *styles.borrow_mut() = None;
        *styles.borrow_mut() =
            Some(Styles::new(&display, &dir, move |e| *sink.borrow_mut() = e.to_vec()));
        Ok(Value::Array(errors.borrow().iter().cloned().map(Value::from).collect()))
    });
}

// fake_<service>(snapshot): the daemon as if it sent this (each domain's fake::snapshot_of; tray's
// fake takes it whole); the first call puts the fake in place of the real backend.
// <service>_requests(): the requests since the last call, as Rust debug text (power's: the
// profiles). <service>_following(): what the backend follows.
fn register_service_fakes(host: &Host, weak: &Weak<Bridge>) {
    let audio = Rc::new(AudioFake::default());
    add_fake(
        host,
        weak,
        "fake_audio",
        &audio,
        |f, v| f.set(snapshot_of(v)),
        |b, f| b.options.services.typed::<crate::services::AudioService>("audio").use_backend(f),
    );
    let requests = audio.clone();
    host.add("audio_requests", move |_| Ok(debug_texts(&requests.take_requests())));
    host.add("audio_following", move |_| {
        let f = audio.following();
        Ok(Value::object([("devices", f.devices.into()), ("streams", f.streams.into())]))
    });
    let battery = Rc::new(BatteryFake::default());
    add_fake(
        host,
        weak,
        "fake_battery",
        &battery,
        |f, v| f.set(battery_snapshot(v)),
        |b, f| {
            b.options.services.typed::<crate::services::BatteryService>("battery").use_backend(f)
        },
    );
    host.add("battery_following", move |_| Ok(battery.following().into()));
    let location = Rc::new(LocationFake::default());
    add_fake(
        host,
        weak,
        "fake_location",
        &location,
        |f, v| f.set(location_snapshot(v)),
        |b, f| {
            b.options.services.typed::<crate::services::LocationService>("location").use_backend(f)
        },
    );
    host.add("location_following", move |_| Ok(location.following().into()));
    register_media_fake(host, weak);
    let power = Rc::new(PowerFake::default());
    add_fake(
        host,
        weak,
        "fake_power",
        &power,
        |f, v| f.set(power_snapshot(v)),
        |b, f| b.options.services.typed::<crate::services::PowerService>("power").use_backend(f),
    );
    host.add("power_requests", move |_| {
        Ok(Value::Array(power.take_requests().into_iter().map(Value::from).collect()))
    });
    register_network_fake(host, weak);
    register_bluetooth_fake(host, weak);
    register_brightness_fake(host, weak);
    register_system_fake(host, weak);
    let sensors = Rc::new(SensorsFake::default());
    add_fake(
        host,
        weak,
        "fake_sensors",
        &sensors,
        |f, v| f.set(sensors_snapshot(v)),
        |b, f| {
            b.options.services.typed::<crate::services::SensorsService>("sensors").use_backend(f)
        },
    );
    host.add("sensors_following", move |_| Ok(sensors.following().into()));
    let tray = Rc::new(TrayFake::default());
    add_fake(host, weak, "fake_tray", &tray, TrayFake::set, |b, f| {
        b.options.services.typed::<crate::services::TrayService>("tray").use_backend(f)
    });
    host.add("tray_following", {
        let tray = tray.clone();
        move |_| Ok(tray.following().into())
    });
    host.add("tray_requests", move |_| Ok(debug_texts(&tray.take_requests())));
}

// media_requests(): the requests since the last call, as Rust debug text.
fn register_media_fake(host: &Host, weak: &Weak<Bridge>) {
    let media = Rc::new(MediaFake::default());
    add_fake(
        host,
        weak,
        "fake_media",
        &media,
        |f, v| f.set(media_snapshot(v)),
        |b, f| b.options.services.typed::<crate::services::MediaService>("media").use_backend(f),
    );
    let requests = media.clone();
    host.add("media_requests", move |_| Ok(debug_texts(&requests.take_requests())));
    host.add("media_following", move |_| {
        let f = media.following();
        Ok(Value::object([("players", f.players.into()), ("position", f.position.into())]))
    });
}

// system_following(): which of its feeds run.
fn register_system_fake(host: &Host, weak: &Weak<Bridge>) {
    let system = Rc::new(SystemFake::default());
    add_fake(
        host,
        weak,
        "fake_system",
        &system,
        |f, v| f.set(system_snapshot(v)),
        |b, f| b.options.services.typed::<crate::services::SystemService>("system").use_backend(f),
    );
    host.add("system_following", move |_| {
        let f = system.following();
        Ok(Value::object([
            ("totals", f.totals.into()),
            ("details", f.details.into()),
            ("processes", f.processes.into()),
        ]))
    });
}

// brightness_requests(): `[id, level]` pairs, `['ddc', 0 or 1]` for the option.
fn register_brightness_fake(host: &Host, weak: &Weak<Bridge>) {
    let brightness = Rc::new(BrightnessFake::default());
    add_fake(
        host,
        weak,
        "fake_brightness",
        &brightness,
        |f, v| f.set(brightness_snapshot(v)),
        |b, f| {
            b.options
                .services
                .typed::<crate::services::BrightnessService>("brightness")
                .use_backend(f)
        },
    );
    let requests = brightness.clone();
    host.add("brightness_requests", move |_| {
        let pair = |(id, level): (String, u32)| Value::Array(vec![id.into(), level.into()]);
        Ok(Value::Array(requests.take_requests().into_iter().map(pair).collect()))
    });
    let on_follow = brightness.clone();
    host.add("fake_brightness_on_follow", move |args| {
        on_follow.set_on_follow(brightness_snapshot(args.get(0)));
        Ok(Value::Null)
    });
    host.add("brightness_following", move |_| {
        let f = brightness.following();
        Ok(Value::object([("levels", f.levels.into()), ("live", f.live.into())]))
    });
}

fn register_network_fake(host: &Host, weak: &Weak<Bridge>) {
    let network = Rc::new(NetworkFake::default());
    add_fake(
        host,
        weak,
        "fake_network",
        &network,
        |f, v| f.set(network_snapshot(v)),
        |b, f| {
            b.options.services.typed::<crate::services::NetworkService>("network").use_backend(f)
        },
    );
    let requests = network.clone();
    host.add("network_requests", move |_| Ok(debug_texts(&requests.take_requests())));
    host.add("network_following", move |_| {
        let f = network.following();
        Ok(Value::object([
            ("state", f.state.into()),
            ("networks", f.networks.into()),
            ("rates", f.rates.into()),
        ]))
    });
}

fn register_bluetooth_fake(host: &Host, weak: &Weak<Bridge>) {
    let bluetooth = Rc::new(BluetoothFake::default());
    add_fake(
        host,
        weak,
        "fake_bluetooth",
        &bluetooth,
        |f, v| f.set(bluetooth_snapshot(v)),
        |b, f| {
            b.options
                .services
                .typed::<crate::services::BluetoothService>("bluetooth")
                .use_backend(f)
        },
    );
    let requests = bluetooth.clone();
    host.add("bluetooth_requests", move |_| Ok(debug_texts(&requests.take_requests())));
    host.add("bluetooth_following", move |_| {
        let f = bluetooth.following();
        Ok(Value::object([("devices", f.devices.into()), ("discovery", f.discovery.into())]))
    });
}

// `name(state)` hands `state` to `fake` through `set`; the first call puts `fake` in place with
// `install`.
fn add_fake<F: 'static>(
    host: &Host,
    weak: &Weak<Bridge>,
    name: &'static str,
    fake: &Rc<F>,
    set: impl Fn(&F, &Value) + 'static,
    install: impl Fn(&Bridge, Rc<F>) + 'static,
) {
    let fake = fake.clone();
    let installed = Cell::new(false);
    add(host, weak, name, move |b, args| {
        set(&fake, args.get(0));
        if !installed.replace(true) {
            install(b, fake.clone());
        }
        Ok(Value::Null)
    });
}

// Each item as Rust debug text.
fn debug_texts(items: &[impl std::fmt::Debug]) -> Value {
    Value::Array(items.iter().map(|i| format!("{i:?}").into()).collect())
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
        let headers = route.get("headers").string_pairs().unwrap_or_default();
        let status = route.get("status").as_i64().and_then(|s| u32::try_from(s).ok());
        let body = route.string("body").unwrap_or_default();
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

// dbus_service(): starts a private bus with fakes::bus's service on it and points
// `bar.dbus`'s system and session buses at it; `ok` with `{ name, path, manager }`. The name isn't
// owned until dbus_own(true); dbus_count(n) sets the service's `Count` as a client would;
// dbus_server(name) sets the server name its `GetServerInformation` answers. The objects of
// register_dbus_objects share its connection, so they belong to the same name.
fn register_dbus_service(host: &Host, weak: &Weak<Bridge>) {
    let running: Rc<RefCell<Option<Running>>> = Rc::default();
    register_dbus_objects(host, &running);
    let service = {
        let running = running.clone();
        move || {
            running
                .borrow()
                .as_ref()
                .map(|r| r.service.clone())
                .ok_or_else(|| HostError::failed("no service"))
        }
    };
    let (for_own, for_count, for_server) = (service.clone(), service.clone(), service);
    add_async(host, weak, "dbus_service", move |b, _, _| {
        let bus = PrivateBus::start().ok_or_else(|| HostError::failed("can't run dbus-daemon"))?;
        let (weak, running) = (Rc::downgrade(b), running.clone());
        Ok(async move {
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
        })
    });
    host.add("dbus_own", move |args| {
        for_own()?.own_name(args.bool(0)?);
        Ok(Value::Null)
    });
    host.add("dbus_count", move |args| {
        for_count()?.set_count(args.u32(0)?);
        Ok(Value::Null)
    });
    host.add("dbus_server", move |args| {
        for_server()?.set_server(&args.string(0)?);
        Ok(Value::Null)
    });
}

/// The private bus while `dbus_service` runs: its service, the connection it serves on, and the
/// scripted objects by path.
struct Running {
    service: Rc<FakeService>,
    server: gio::DBusConnection,
    objects: RefCell<HashMap<String, FakeObject>>,
    _bus: PrivateBus,
}

// On dbus_service's bus, under its name: dbus_object(path, xml) registers a scripted object
// (fakes::object), replacing one at `path`; dbus_reply(path, method, text) sets what a method
// answers, dbus_property(path, name, text, invalidate) sets and announces a property, both as
// GVariant text; dbus_calls(path) is every call so far.
fn register_dbus_objects(host: &Host, running: &Rc<RefCell<Option<Running>>>) {
    let at = |running: &Rc<RefCell<Option<Running>>>| {
        let running = running.clone();
        move |path: &str, f: &dyn Fn(&FakeObject) -> Result<Value, HostError>| {
            let running = running.borrow();
            let r = running.as_ref().ok_or_else(|| HostError::failed("no service"))?;
            let objects = r.objects.borrow();
            f(objects.get(path).ok_or_else(|| HostError::failed("no object there"))?)
        }
    };
    let registering = running.clone();
    host.add("dbus_object", move |args| {
        let running = registering.borrow();
        let r = running.as_ref().ok_or_else(|| HostError::failed("no service"))?;
        let path = args.string(0)?;
        let object = FakeObject::start(&r.server, &path, &args.string(1)?)?;
        r.objects.borrow_mut().remove(&path);
        r.objects.borrow_mut().insert(path, object);
        Ok(Value::Null)
    });
    let reply = at(running);
    host.add("dbus_reply", move |args| {
        let (method, text) = (args.string(1)?, args.string(2)?);
        reply(&args.string(0)?, &|o| Ok(o.reply(&method, &text).map(|()| Value::Null)?))
    });
    let property = at(running);
    host.add("dbus_property", move |args| {
        let (name, text, invalidate) = (args.string(1)?, args.string(2)?, args.bool(3)?);
        property(&args.string(0)?, &|o| {
            Ok(o.set_property(&name, &text, invalidate).map(|()| Value::Null)?)
        })
    });
    let calls = at(running);
    host.add("dbus_calls", move |args| calls(&args.string(0)?, &|o| Ok(Value::from(o.calls()))));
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
