// Host functions for I/O: cancel tokens, `pick`, file reads and watches, HTTP, sockets, WebSockets
// and processes. Requests and openings take a token and a callback last (calls.rs).
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::gio;

use super::bindings::{HostFuture, io as host_io};
use super::calls::open_async;
use super::guards::Token;
use super::{Bridge, Events, Handle};
use crate::engine::Host;
use crate::host::files::{self, FileWatch};
use crate::host::net::http;
use crate::host::net::websocket::{self, WebSocket};
use crate::host::{pick, secrets};
use crate::platform::io::streams::{Ended, Stdin, Stream};
use crate::value::{HostError, Value};

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    host_io::register(host, weak, Rc::new(Handlers));
}

struct Handlers;

impl host_io::Handlers for Handlers {
    fn token(&self, b: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(b.handles.insert(Handle::new(Token(gio::Cancellable::new()))).into())
    }

    fn pick(
        &self,
        _: &Rc<Bridge>,
        program: String,
        json: String,
        _: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        Ok(Box::pin(async move { pick::apply_on_pool(program, json).await.map(Value::Json) }))
    }

    fn read_file(
        &self,
        _: &Rc<Bridge>,
        path: String,
        pick: Option<String>,
        _: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        let path = PathBuf::from(path);
        Ok(Box::pin(async move { files::read(path, pick).await.map(Value::from) }))
    }

    fn watch_file(
        &self,
        _: &Rc<Bridge>,
        path: String,
        events: Events,
    ) -> Result<Handle, HostError> {
        let changed = events.to("changed");
        let watch = FileWatch::new(move |_| changed(Value::Null));
        watch.watch([path]);
        Ok(Handle::new(watch))
    }

    fn secret(
        &self,
        b: &Rc<Bridge>,
        name: String,
        _: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        let (keyring, dir) = (b.options.keyring.clone(), b.options.config_dir.clone());
        Ok(Box::pin(async move { secrets::lookup(keyring, dir, name).await.map(Value::from) }))
    }

    fn http(
        &self,
        b: &Rc<Bridge>,
        request: &Value,
        cancel: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        send_http(b, request, cancel)
    }

    fn socket(&self, b: &Rc<Bridge>, path: String, events: Events) -> Result<Handle, HostError> {
        Ok(connect_socket(b, path, events))
    }

    fn websocket(
        &self,
        b: &Rc<Bridge>,
        url: String,
        headers: Vec<(String, String)>,
        protocols: Vec<String>,
        max_message_bytes: u32,
        request_id: String,
        events: Events,
    ) -> Result<Handle, HostError> {
        let to = websocket::Connect { url, headers, protocols, max_message_bytes, request_id };
        Ok(connect_websocket(b, to, events))
    }

    fn spawn(
        &self,
        _: &Rc<Bridge>,
        argv: Vec<String>,
        env: Vec<(String, String)>,
        input: bool,
        events: Events,
    ) -> Result<Handle, HostError> {
        spawn_process(argv, env, input, events)
    }

    fn spawn_detached(&self, _: &Rc<Bridge>, argv: Vec<String>) -> Result<Value, HostError> {
        if argv.is_empty() {
            return Err(HostError::invalid("an empty command"));
        }
        let argv: Vec<&std::ffi::OsStr> = argv.iter().map(std::ffi::OsStr::new).collect();
        let flags = gio::SubprocessFlags::STDOUT_SILENCE | gio::SubprocessFlags::STDERR_SILENCE;
        let child = gio::Subprocess::newv(&argv, flags)?;
        child.wait_async(gio::Cancellable::NONE, |_| {});
        Ok(Value::Null)
    }

    fn write(&self, b: &Rc<Bridge>, stream: u32, text: String) -> Result<Value, HostError> {
        if b.handles.with_stream(stream, |s| s.write(&text)).is_some() {
            return Ok(Value::Null);
        }
        b.handles
            .with_websocket(stream, |socket| socket.send(&text))
            .ok_or_else(|| HostError::failed("the stream is closed"))??;
        Ok(Value::Null)
    }
}

// websocket(url, headers, protocols, max_message_bytes, request_id): `ready` once connected (or
// `err`), then `message` with each message's `{ text, id }` (`id`: the number or string under
// `request_id`, else null) and `ended` with `{ error }`.
fn connect_websocket(b: &Rc<Bridge>, to: websocket::Connect, events: Events) -> Handle {
    let cancel = gio::Cancellable::new();
    let (session, open_cancel) = (b.options.http.session().clone(), cancel.clone());
    let deliver = events.to::<Value>("message");
    let on_message = move |message: websocket::Message| deliver(message.into_value());
    let end = events.clone();
    let on_end = move |error: Option<String>| end.end(Value::object([("error", error.into())]));
    open_async(b, "websocket", events, cancel, async move {
        let socket = WebSocket::connect(&session, to, &open_cancel, on_message, on_end).await?;
        Ok(Handle::new(socket))
    })
}

// http({ method, url, headers, body, timeout, pick }): `{ status, reason, headers, text, picked }`,
// for any status; `headers` maps lower-case names to values, repeats joined by `, `. `picked`
// (parsed by the engine) replaces `text` when a 2xx body was picked.
fn send_http(
    b: &Rc<Bridge>,
    fields: &Value,
    cancel: &gio::Cancellable,
) -> Result<HostFuture<Value>, HostError> {
    let request = http_request(fields)?;
    let (session, cancel) = (b.options.http.clone(), cancel.clone());
    Ok(Box::pin(async move {
        let response = session.send(request, &cancel).await?;
        Ok(Value::object([
            ("status", response.status.into()),
            ("reason", response.reason.into()),
            ("headers", header_object(response.headers)),
            ("text", response.text.into()),
            ("picked", response.picked.map(Value::Json).into()),
        ]))
    }))
}

fn http_request(fields: &Value) -> Result<http::Request, HostError> {
    let text = |key| fields.get(key).as_str().map(String::from);
    let headers = fields
        .get("headers")
        .string_pairs()
        .ok_or_else(|| HostError::invalid("headers is an object"))?;
    let timeout = fields.get("timeout").as_f64().filter(|s| *s > 0.0);
    let timeout = timeout.and_then(|s| Duration::try_from_secs_f64(s).ok());
    Ok(http::Request {
        method: text("method").ok_or_else(|| HostError::invalid("no method"))?,
        url: text("url").ok_or_else(|| HostError::invalid("no url"))?,
        headers,
        body: text("body"),
        timeout: timeout.ok_or_else(|| HostError::invalid("no timeout"))?,
        pick: text("pick"),
    })
}

fn header_object(headers: Vec<(String, String)>) -> Value {
    let mut joined: Vec<(String, String)> = Vec::new();
    for (name, value) in headers {
        match joined.iter_mut().find(|(n, _)| *n == name) {
            Some((_, all)) => {
                all.push_str(", ");
                all.push_str(&value);
            }
            None => joined.push((name, value)),
        }
    }
    Value::object(joined.into_iter().map(|(n, v)| (n, Value::from(v))))
}

// socket(path): `ready` once connected (or `err`), then `lines` and `ended` with `{ error, status }`.
fn connect_socket(b: &Rc<Bridge>, path: String, events: Events) -> Handle {
    let cancel = gio::Cancellable::new();
    let open_cancel = cancel.clone();
    let (on_lines, on_end) = stream_events(events.clone());
    open_async(b, "socket", events, cancel, async move {
        let stream = Stream::connect(&path, &open_cancel, on_lines, on_end).await?;
        Ok(Handle::new(stream))
    })
}

// spawn(argv, env, input): the stream, at once; then `lines` and `ended` with `{ error, status,
// stderr }`. Without `input`, the child's stdin is empty rather than a pipe nothing writes to.
fn spawn_process(
    argv: Vec<String>,
    env: Vec<(String, String)>,
    input: bool,
    events: Events,
) -> Result<Handle, HostError> {
    // GLib asserts on an empty argv.
    if argv.is_empty() {
        return Err(HostError::invalid("argv is empty"));
    }
    let stdin = if input { Stdin::Pipe } else { Stdin::Empty };
    let (on_lines, on_end) = stream_events(events);
    Ok(Handle::new(Stream::spawn(&argv, &env, stdin, on_lines, on_end)?))
}

// A stream's lines and end as reports.
fn stream_events(events: Events) -> (impl FnMut(String) + 'static, impl FnOnce(Ended) + 'static) {
    let on_lines = events.to("lines");
    let on_end = move |ended: Ended| {
        events.end(Value::object([
            ("error", ended.error.into()),
            ("status", ended.status.into()),
            ("stderr", ended.stderr.into()),
        ]));
    };
    (on_lines, on_end)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn request(timeout: f64) -> Result<http::Request, HostError> {
        http_request(&Value::object([
            ("method", "GET".into()),
            ("url", "http://localhost/".into()),
            ("headers", Value::object::<&str>([])),
            ("timeout", timeout.into()),
        ]))
    }

    #[test]
    fn a_timeout_out_of_range_is_an_error_not_a_panic() {
        assert_eq!(request(2.5).map(|r| r.timeout).ok(), Some(Duration::from_millis(2500)));
        for bad in [0.0, -1.0, f64::NAN, f64::INFINITY, 1e300] {
            assert!(request(bad).is_err(), "{bad}");
        }
    }
}
