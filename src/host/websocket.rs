// WebSocket for `bar.ws` (api.md, "Network"): a libsoup connection on the main context, pinged
// to keep it alive. Reconnecting and matching replies are the JS layer's.
use std::cell::RefCell;
use std::rc::Rc;
use std::time::Duration;

use gtk::glib::translate::IntoGlib;
use gtk::{gio, glib};
use soup::prelude::*;

use crate::engine::{HostError, Value};
use crate::guard::Handlers;
use crate::host::frame_id::{self, FrameId};

const CONNECT_TIMEOUT: Duration = Duration::from_secs(10);
/// Seconds between pings, and how long a pong may take before the connection counts as lost.
const KEEPALIVE_S: u32 = 30;
const PONG_TIMEOUT_S: u32 = 10;

/// What a connection was opened with.
pub struct Connect {
    pub url: String,
    pub headers: Vec<(String, String)>,
    pub protocols: Vec<String>,
    /// The largest message accepted, in bytes; a bigger one closes the connection.
    pub max_message_bytes: u32,
    /// The top-level field messages carry their request id in.
    pub request_id: String,
}

/// A text message, and the request id it carries, found without parsing the rest of it.
pub struct Message {
    pub text: String,
    pub id: Option<FrameId>,
}

impl Message {
    /// `{ text, id }`, `id` null when there is none.
    pub fn into_value(self) -> Value {
        let id = match self.id {
            Some(FrameId::Number(n)) => Value::from(n),
            Some(FrameId::Text(s)) => Value::from(s),
            None => Value::Null,
        };
        Value::object([("text", Value::from(self.text)), ("id", id)])
    }
}

/// An open connection. Dropping it closes it with `1000` (normal) and stops its callbacks.
pub struct WebSocket {
    connection: soup::WebsocketConnection,
    handlers: Handlers<soup::WebsocketConnection>,
}

impl WebSocket {
    /// Connects, then calls `on_message` with each message's text and `on_end` once with the
    /// reason it closed, unless it's dropped first.
    pub async fn connect(
        session: &soup::Session,
        to: Connect,
        on_message: impl Fn(Message) + 'static,
        on_end: impl FnOnce(Option<String>) + 'static,
    ) -> Result<Self, HostError> {
        let message = handshake(&to)?;
        let opening = open(session.clone(), message, to.protocols);
        let connection =
            super::within(CONNECT_TIMEOUT, opening, || "timed out connecting".into()).await?;
        connection.set_max_incoming_payload_size(u64::from(to.max_message_bytes));
        connection.set_keepalive_interval(KEEPALIVE_S);
        connection.set_keepalive_pong_timeout(PONG_TIMEOUT_S);
        let on_message = with_id(to.request_id, on_message);
        let handlers = Handlers::new(&connection, watch(&connection, on_message, on_end));
        Ok(Self { connection, handlers })
    }

    pub fn send(&self, text: &str) -> Result<(), HostError> {
        if self.connection.state() != soup::WebsocketState::Open {
            return Err(HostError::failed("the connection is closed"));
        }
        self.connection.send_text(text);
        Ok(())
    }
}

impl Drop for WebSocket {
    fn drop(&mut self) {
        self.handlers.disconnect();
        if self.connection.state() == soup::WebsocketState::Open {
            self.connection.close(1000, None);
        }
    }
}

fn handshake(to: &Connect) -> Result<soup::Message, HostError> {
    let message = soup::Message::new("GET", &to.url)
        .map_err(|_| HostError::failed(format!("not a URL: {}", to.url)))?;
    if let Some(headers) = message.request_headers() {
        for (name, value) in &to.headers {
            headers.replace(name, value);
        }
    }
    Ok(message)
}

async fn open(
    session: soup::Session,
    message: soup::Message,
    protocols: Vec<String>,
) -> Result<soup::WebsocketConnection, HostError> {
    let opening = gio::GioFuture::new(&message, move |message, cancel, done| {
        let protocols: Vec<&str> = protocols.iter().map(String::as_str).collect();
        let priority = glib::Priority::DEFAULT;
        session.websocket_connect_async(message, None, &protocols, priority, Some(cancel), |r| {
            done.resolve(r)
        });
    });
    Ok(opening.await?)
}

// `on_message` given each text with its id.
fn with_id(field: String, on_message: impl Fn(Message) + 'static) -> impl Fn(String) + 'static {
    move |text| {
        let id = frame_id::find(&text, &field);
        on_message(Message { text, id });
    }
}

// The messages and the end: the last error seen, or the close code and reason.
fn watch(
    connection: &soup::WebsocketConnection,
    on_message: impl Fn(String) + 'static,
    on_end: impl FnOnce(Option<String>) + 'static,
) -> Vec<glib::SignalHandlerId> {
    let error: Rc<RefCell<Option<String>>> = Rc::default();
    let seen = error.clone();
    let on_end = RefCell::new(Some(on_end));
    vec![
        connection.connect_message(move |_, kind, bytes| {
            // JS gets text; a binary frame has no faithful text form.
            if kind != soup::WebsocketDataType::Text.into_glib() {
                log::debug!(target: "websocket", "dropped a binary message of {} bytes", bytes.len());
                return;
            }
            on_message(String::from_utf8_lossy(bytes).into_owned());
        }),
        connection.connect_error(move |_, e| *seen.borrow_mut() = Some(e.message().to_owned())),
        connection.connect_closed(move |c| {
            let reason = error.take().or_else(|| abnormal(c));
            if let Some(on_end) = on_end.take() {
                on_end(reason);
            }
        }),
    ]
}

/// The close code and reason, unless it closed normally (`1000`) or going away (`1001`).
fn abnormal(connection: &soup::WebsocketConnection) -> Option<String> {
    let code = connection.close_code();
    if code == 1000 || code == 1001 {
        return None;
    }
    let data = connection.close_data().map(String::from).unwrap_or_default();
    Some(format!("closed with {code} {data}").trim_end().to_owned())
}

#[cfg(test)]
#[path = "websocket_tests.rs"]
mod tests;
