// Local HTTP/WebSocket server and Unix socket server for JS tests (`lunebar --test`).
use std::cell::RefCell;
use std::path::Path;
use std::rc::Rc;

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use crate::bridge::{Bridge, Events, Handle, Resource};
use crate::fakes::server::{FakeServer, Hit, Route};
use crate::platform::io::lines::pump;
use crate::value::{HostError, Value};

#[derive(Default)]
pub(super) struct Http {
    server: RefCell<Option<Rc<FakeServer>>>,
}

impl Http {
    fn server(&self) -> Result<Rc<FakeServer>, HostError> {
        let mut slot = self.server.borrow_mut();
        if slot.is_none() {
            *slot = Some(Rc::new(FakeServer::start()?));
        }
        slot.clone().ok_or_else(|| HostError::failed("no server"))
    }

    pub(super) fn server_url(&self) -> Result<Value, HostError> {
        Ok(self.server()?.url().into())
    }

    pub(super) fn route(&self, path: &str, route: &Value) -> Result<Value, HostError> {
        let headers = route.get("headers").string_pairs().unwrap_or_default();
        let status = route.get("status").as_i64().and_then(|s| u32::try_from(s).ok());
        let body = route.string("body").unwrap_or_default();
        self.server()?.route(path, Route { status: status.unwrap_or(200), headers, body });
        Ok(Value::Null)
    }

    pub(super) fn hits(&self) -> Result<Value, HostError> {
        Ok(Value::Array(self.server()?.hits().iter().map(hit).collect()))
    }

    pub(super) fn ws_push(&self, text: &str) -> Result<Value, HostError> {
        self.server()?.push(text);
        Ok(Value::Null)
    }

    pub(super) fn ws_close(&self, code: u32) -> Result<Value, HostError> {
        let code = u16::try_from(code).map_err(|_| HostError::invalid("a close code"))?;
        self.server()?.close_sockets(code);
        Ok(Value::Null)
    }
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

pub(super) fn serve(path: &str, events: Events) -> Result<Handle, HostError> {
    Ok(Handle::new(TestServer::listen(path, events.to("line"))?))
}

pub(super) fn server_send(b: &Bridge, server: u32, text: &str) -> Result<Value, HostError> {
    with_server(b, server, |s| s.send(text))
}

pub(super) fn server_drop(b: &Bridge, server: u32) -> Result<Value, HostError> {
    with_server(b, server, TestServer::drop_client)
}

fn with_server(b: &Bridge, id: u32, f: impl FnOnce(&TestServer)) -> Result<Value, HostError> {
    b.handles().with(id, f).ok_or_else(|| HostError::invalid("no such server"))?;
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

impl Resource for TestServer {
    const KIND: &'static str = "test";
}
