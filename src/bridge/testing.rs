// Host functions for JS tests only (`lunebar --test`): files in a temp folder and a Unix socket
// server to test clients against. Never installed for a config.
use std::cell::RefCell;
use std::path::Path;
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::{Bridge, Handle, add};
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

fn with_server(b: &Bridge, id: u32, f: impl FnOnce(&TestServer)) -> Result<Value, HostError> {
    b.handles.with(id, |h| match h {
        Some(Handle::Test(any)) => any
            .downcast_ref::<TestServer>()
            .map(f)
            .ok_or_else(|| HostError::invalid("not a server")),
        _ => Err(HostError::invalid("no such server")),
    })?;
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
