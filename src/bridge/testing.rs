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
use crate::compositor::caps::{Cap, Caps};
use crate::compositor::fake::Fake;
use crate::compositor::items::{Window, Workspace};
use crate::engine::{Delivery, Host, HostError, Value};
use crate::host::lines::pump;

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    host.add("temp_dir", |_| {
        let dir = std::env::temp_dir().join(format!("lunebar-test-{}", glib::uuid_string_random()));
        std::fs::create_dir_all(&dir).map_err(|e| HostError::failed(e.to_string()))?;
        Ok(dir.to_string_lossy().into_owned().into())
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
