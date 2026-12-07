use std::cell::Cell;

use super::*;
use crate::host::fake_server::{FakeServer, WEBSOCKET_PATH};
use crate::host::http::Http;
use crate::testing::{on_main_context, run_until};

type Received = Rc<RefCell<Vec<String>>>;
type End = Rc<RefCell<Option<Option<String>>>>;

fn connect(server: &FakeServer, received: &Received, end: &End) -> Result<WebSocket, HostError> {
    let to = Connect {
        url: format!("{}{WEBSOCKET_PATH}", server.url().replacen("http", "ws", 1)),
        headers: vec![("X-Key".into(), "k".into())],
        protocols: Vec::new(),
    };
    let (received, end) = (received.clone(), end.clone());
    let http = Http::new(None);
    glib::MainContext::default().block_on(WebSocket::connect(
        http.session(),
        to,
        move |text| received.borrow_mut().push(text),
        move |reason| *end.borrow_mut() = Some(reason),
    ))
}

#[test]
fn sends_and_receives_text() {
    on_main_context(|| {
        let server = FakeServer::start().unwrap();
        let (received, end) = (Received::default(), End::default());
        let socket = connect(&server, &received, &end).unwrap();
        socket.send("{\"id\":1}").unwrap();
        assert!(run_until(|| received.borrow().len() == 1), "the echo");
        server.push("hello");
        assert!(run_until(|| received.borrow().len() == 2));
        assert_eq!(*received.borrow(), ["{\"id\":1}", "hello"]);
        let hit = &server.hits()[0];
        assert!(hit.headers.iter().any(|(n, v)| n == "x-key" && v == "k"), "{:?}", hit.headers);
    });
}

#[test]
fn reports_an_abnormal_close() {
    on_main_context(|| {
        let server = FakeServer::start().unwrap();
        let (received, end) = (Received::default(), End::default());
        let socket = connect(&server, &received, &end).unwrap();
        server.close_sockets(4000);
        assert!(run_until(|| end.borrow().is_some()));
        assert_eq!(*end.borrow(), Some(Some("closed with 4000".into())));
        assert!(socket.send("late").is_err());
    });
}

#[test]
fn dropping_closes_it_without_calling_back() {
    on_main_context(|| {
        let server = FakeServer::start().unwrap();
        let (received, end) = (Received::default(), End::default());
        drop(connect(&server, &received, &end).unwrap());
        let settled = Cell::new(0);
        run_until(|| {
            settled.set(settled.get() + 1);
            settled.get() > 50
        });
        assert_eq!(*end.borrow(), None);
    });
}

#[test]
fn a_refused_connection_fails() {
    on_main_context(|| {
        // A port nothing listens on.
        let listener = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
        let port = listener.local_addr().unwrap().port();
        drop(listener);
        let to =
            Connect { url: format!("ws://127.0.0.1:{port}/"), headers: vec![], protocols: vec![] };
        let http = Http::new(None);
        let connecting = WebSocket::connect(http.session(), to, |_| {}, |_| {});
        assert!(glib::MainContext::default().block_on(connecting).is_err());
    });
}
