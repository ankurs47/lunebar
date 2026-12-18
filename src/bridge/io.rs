// Host functions for I/O: cancel tokens, `pick`, file reads and watches, HTTP, sockets, WebSockets
// and processes. Requests and openings take a token and a callback last (calls.rs).
use std::future::Future;
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::gio;

use super::guards::Token;
use super::{Bridge, Events, Handle, add, add_async, add_opening, add_subscription};
use crate::engine::{Args, Host, HostError, Value};
use crate::host::files::{self, FileWatch};
use crate::host::streams::{Ended, Stdin, Stream};
use crate::host::websocket::{self, WebSocket};
use crate::host::{http, pick, secrets};

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    // token(): a cancel token for an owner; freeing it cancels the calls that took it.
    add(host, weak, "token", |b, _| {
        Ok(b.handles.insert(Handle::new(Token(gio::Cancellable::new()))).into())
    });
    // pick(program, json): `json` reduced on the pool, as JSON text.
    add_async(host, weak, "pick", |_, args, _| {
        let (program, json) = (args.string(0)?, args.string(1)?);
        Ok(async move { pick::apply_on_pool(program, json).await.map(Value::from) })
    });
    // read_file(path, pick): the text, or null when missing.
    add_async(host, weak, "read_file", |_, args, _| {
        let (path, program) = (PathBuf::from(args.string(0)?), args.opt_string(1)?);
        Ok(async move { files::read(path, program).await.map(Value::from) })
    });
    // watch_file(path): `changed` after each save settles.
    add_subscription(host, weak, "watch_file", |_, args, events| {
        let changed = events.to("changed");
        let watch = FileWatch::new(move |_| changed(Value::Null));
        watch.watch([args.string(0)?]);
        Ok(Handle::new(watch))
    });
    // secret(name): the keyring's secret, else the secrets folder's.
    add_async(host, weak, "secret", |b, args, _| {
        let (keyring, dir) = (b.options.keyring.clone(), b.options.config_dir.clone());
        let name = args.string(0)?;
        Ok(async move { secrets::lookup(keyring, dir, name).await.map(Value::from) })
    });
    add_async(host, weak, "http", send_http);
    add_opening(host, weak, "socket", connect_socket);
    add_opening(host, weak, "websocket", connect_websocket);
    add_subscription(host, weak, "spawn", spawn_process);
    // spawn_detached(argv): starts a program detached from the bar (bar.spawn); never waited on
    // by JS and not stopped with any owner. Its exit is reaped, its output dropped.
    host.add("spawn_detached", |args| {
        let argv = args.strings(0)?;
        if argv.is_empty() {
            return Err(HostError::invalid("an empty command"));
        }
        let argv: Vec<&std::ffi::OsStr> = argv.iter().map(std::ffi::OsStr::new).collect();
        let flags = gio::SubprocessFlags::STDOUT_SILENCE | gio::SubprocessFlags::STDERR_SILENCE;
        let child = gio::Subprocess::newv(&argv, flags)?;
        child.wait_async(gio::Cancellable::NONE, |_| {});
        Ok(Value::Null)
    });
    // write(stream, text): queued after earlier writes; on a WebSocket, one text message.
    add(host, weak, "write", |b, args| {
        let (id, text) = (args.u32(0)?, args.string(1)?);
        if b.handles.with_stream(id, |stream| stream.write(&text)).is_some() {
            return Ok(Value::Null);
        }
        b.handles
            .with_websocket(id, |socket| socket.send(&text))
            .ok_or_else(|| HostError::failed("the stream is closed"))??;
        Ok(Value::Null)
    });
}

// websocket(url, headers, protocols, max_message_bytes, request_id): the connection; then `message`
// with each message's `{ text, id }` (`id`: the number or string under `request_id`, else null)
// and `ended` with `{ error }`.
fn connect_websocket(
    b: &Rc<Bridge>,
    args: Args,
    events: Events,
    cancel: &gio::Cancellable,
) -> Result<impl Future<Output = Result<Handle, HostError>> + use<>, HostError> {
    let headers = args.string_map(1)?;
    let to = websocket::Connect {
        url: args.string(0)?,
        headers,
        protocols: args.strings(2)?,
        max_message_bytes: args.u32(3)?,
        request_id: args.string(4)?,
    };
    let (session, cancel) = (b.options.http.session().clone(), cancel.clone());
    let deliver = events.to::<Value>("message");
    let on_message = move |message: websocket::Message| deliver(message.into_value());
    let on_end = move |error: Option<String>| events.end(Value::object([("error", error.into())]));
    Ok(async move {
        let socket = WebSocket::connect(&session, to, &cancel, on_message, on_end).await?;
        Ok(Handle::new(socket))
    })
}

// http({ method, url, headers, body, timeout, pick }): `{ status, reason, headers, text, picked }`,
// for any status; `headers` maps lower-case names to values, repeats joined by `, `. `picked` (the
// JSON text) replaces `text` when a 2xx body was picked.
fn send_http(
    b: &Rc<Bridge>,
    args: Args,
    cancel: &gio::Cancellable,
) -> Result<impl Future<Output = Result<Value, HostError>> + use<>, HostError> {
    let request = http_request(args.get(0))?;
    let (session, cancel) = (b.options.http.clone(), cancel.clone());
    Ok(async move {
        let response = session.send(request, &cancel).await?;
        Ok(Value::object([
            ("status", response.status.into()),
            ("reason", response.reason.into()),
            ("headers", header_object(response.headers)),
            ("text", response.text.into()),
            ("picked", response.picked.into()),
        ]))
    })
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

// socket(path): the stream; then `lines` and `ended` with `{ error, status }`.
fn connect_socket(
    _: &Rc<Bridge>,
    args: Args,
    events: Events,
    cancel: &gio::Cancellable,
) -> Result<impl Future<Output = Result<Handle, HostError>> + use<>, HostError> {
    let (path, cancel) = (args.string(0)?, cancel.clone());
    let (on_lines, on_end) = stream_events(events);
    Ok(async move {
        let stream = Stream::connect(&path, &cancel, on_lines, on_end).await?;
        Ok(Handle::new(stream))
    })
}

// spawn(argv, env, input): the stream, at once; then `lines` and `ended` with `{ error, status,
// stderr }`. Without `input`, the child's stdin is empty rather than a pipe nothing writes to.
fn spawn_process(_: &Rc<Bridge>, args: Args, events: Events) -> Result<Handle, HostError> {
    let argv = args.strings(0)?;
    // GLib asserts on an empty argv.
    if argv.is_empty() {
        return Err(HostError::invalid("argv is empty"));
    }
    let env = args.string_map(1)?;
    let stdin = if args.bool(2)? { Stdin::Pipe } else { Stdin::Empty };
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
