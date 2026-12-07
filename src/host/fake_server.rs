// A local HTTP server for tests of `bar.http` and `bar.ws`: canned responses by path, answering
// `If-None-Match` with `304` when a route has an `ETag`, and a record of each request.
use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use gtk::glib;
use soup::prelude::*;

#[derive(Clone, Debug, Default)]
pub struct Route {
    pub status: u32,
    pub headers: Vec<(String, String)>,
    pub body: String,
}

/// A request the server got.
#[derive(Clone, Debug)]
pub struct Hit {
    pub method: String,
    pub path: String,
    /// As sent, without the `?`; empty without one.
    pub query: String,
    /// Names in lower case.
    pub headers: Vec<(String, String)>,
    pub body: String,
}

pub struct FakeServer {
    server: soup::Server,
    routes: Rc<RefCell<HashMap<String, Route>>>,
    hits: Rc<RefCell<Vec<Hit>>>,
    sockets: Rc<RefCell<Vec<soup::WebsocketConnection>>>,
}

/// Where the server accepts WebSocket connections; each echoes what it's sent, except messages
/// that contain `SILENT`.
pub const WEBSOCKET_PATH: &str = "/ws";
pub const SILENT: &str = "silent";

impl FakeServer {
    /// Listening on a free port of the loopback address.
    pub fn start() -> Result<Self, glib::Error> {
        let server = soup::Server::builder().build();
        let routes: Rc<RefCell<HashMap<String, Route>>> = Rc::default();
        let hits: Rc<RefCell<Vec<Hit>>> = Rc::default();
        let (table, record) = (routes.clone(), hits.clone());
        server.add_handler(None, move |_, message, path, _| {
            record.borrow_mut().push(hit(message, path));
            answer(message, table.borrow().get(path));
        });
        let sockets: Rc<RefCell<Vec<soup::WebsocketConnection>>> = Rc::default();
        let (record, open) = (hits.clone(), sockets.clone());
        server.add_websocket_handler(
            Some(WEBSOCKET_PATH),
            None,
            &[],
            move |_, message, path, c| {
                record.borrow_mut().push(hit(message, path));
                c.connect_message(|c, _, bytes| {
                    let text = String::from_utf8_lossy(bytes);
                    if c.state() == soup::WebsocketState::Open && !text.contains(SILENT) {
                        c.send_text(&text);
                    }
                });
                open.borrow_mut().push(c.clone());
            },
        );
        server.listen_local(0, soup::ServerListenOptions::IPV4_ONLY)?;
        Ok(Self { server, routes, hits, sockets })
    }

    /// Sends `text` on each open WebSocket connection.
    pub fn push(&self, text: &str) {
        self.open_sockets().iter().for_each(|c| c.send_text(text));
    }

    /// Closes each open WebSocket connection with `code`.
    pub fn close_sockets(&self, code: u16) {
        self.open_sockets().iter().for_each(|c| c.close(code, None));
    }

    fn open_sockets(&self) -> Vec<soup::WebsocketConnection> {
        let mut sockets = self.sockets.borrow_mut();
        sockets.retain(|c| c.state() == soup::WebsocketState::Open);
        sockets.clone()
    }

    /// `http://127.0.0.1:<port>`, without a trailing slash.
    pub fn url(&self) -> String {
        let uri = self.server.uris().into_iter().next();
        let port = uri.map(|u| u.port()).unwrap_or_default();
        format!("http://127.0.0.1:{port}")
    }

    pub fn route(&self, path: &str, route: Route) {
        self.routes.borrow_mut().insert(path.to_owned(), route);
    }

    pub fn hits(&self) -> Vec<Hit> {
        self.hits.borrow().clone()
    }
}

fn hit(message: &soup::ServerMessage, path: &str) -> Hit {
    let mut headers = Vec::new();
    if let Some(received) = message.request_headers() {
        received.foreach(|name, value| headers.push((name.to_ascii_lowercase(), value.to_owned())));
    }
    let body = message.request_body().and_then(|b| b.flatten());
    Hit {
        method: message.method().map(String::from).unwrap_or_default(),
        path: path.to_owned(),
        query: message.uri().and_then(|u| u.query()).map(String::from).unwrap_or_default(),
        headers,
        body: body.map(|b| String::from_utf8_lossy(&b).into_owned()).unwrap_or_default(),
    }
}

fn answer(message: &soup::ServerMessage, route: Option<&Route>) {
    let Some(route) = route else {
        message.set_status(404, None);
        return;
    };
    if let Some(sent) = message.response_headers() {
        route.headers.iter().for_each(|(name, value)| sent.append(name, value));
    }
    if is_unchanged(message, route) {
        message.set_status(304, None);
        return;
    }
    message.set_status(route.status, None);
    let content_type = route.headers.iter().find(|(n, _)| n.eq_ignore_ascii_case("content-type"));
    let content_type = content_type.map_or("text/plain", |(_, v)| v.as_str());
    message.set_response(Some(content_type), soup::MemoryUse::Copy, route.body.as_bytes());
}

fn is_unchanged(message: &soup::ServerMessage, route: &Route) -> bool {
    let tag = route.headers.iter().find(|(n, _)| n.eq_ignore_ascii_case("etag"));
    let asked = message.request_headers().and_then(|h| h.one("If-None-Match"));
    matches!((tag, asked), (Some((_, tag)), Some(asked)) if *tag == asked.as_str())
}
