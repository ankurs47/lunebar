// Host functions for I/O: cancel tokens, `pick`, file reads and watches, HTTP, sockets, WebSockets
// and processes.
// Calls that wait take a callback id and a token (0 for none) and answer with `ok` or `err`.
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::gio;
use gtk::gio::prelude::*;

use super::{Bridge, Handle, add};
use crate::engine::{Delivery, Host, HostError, Value};
use crate::host::files::{self, FileWatch};
use crate::host::streams::{Ended, Stream};
use crate::host::websocket::{self, WebSocket};
use crate::host::{http, pick, pool, secrets};

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    // token(): a cancel token for an owner; freeing it cancels the calls that took it.
    add(host, weak, "token", |b, _| {
        Ok(b.handles.insert(Handle::Token(gio::Cancellable::new())).into())
    });
    // pick(program, json, token, callback): `json` reduced on the pool.
    add(host, weak, "pick", |b, args| {
        let (program, json) = (args.string(0)?, args.string(1)?);
        b.spawn_call(args.u32(3)?, args.u32(2)?, async move {
            let reduced = pool::run(move || pick::apply(&program, json.as_bytes())).await;
            reduced.map_err(|_| HostError::failed("pick panicked"))?.map(Value::from)
        });
        Ok(Value::Null)
    });
    // read_file(path, pick, token, callback): the text, or null when missing.
    add(host, weak, "read_file", |b, args| {
        let (path, program) = (PathBuf::from(args.string(0)?), args.opt_string(1)?);
        b.spawn_call(args.u32(3)?, args.u32(2)?, async move {
            files::read(path, program).await.map(Value::from)
        });
        Ok(Value::Null)
    });
    // watch_file(path, callback): `changed` after each save settles.
    add(host, weak, "watch_file", |b, args| {
        let (path, callback) = (args.string(0)?, args.u32(1)?);
        let weak = Rc::downgrade(b);
        let watch = FileWatch::new(move |_| {
            if let Some(bridge) = weak.upgrade() {
                bridge.deliver(Delivery::new(callback, "changed", Value::Null));
            }
        });
        watch.watch([path]);
        Ok(b.handles.insert(Handle::Watch(watch)).into())
    });
    // secret(name, token, callback): the keyring's secret, else the secrets folder's.
    add(host, weak, "secret", |b, args| {
        let (keyring, dir) = (b.options.keyring.clone(), b.options.config_dir.clone());
        let name = args.string(0)?;
        b.spawn_call(args.u32(2)?, args.u32(1)?, async move {
            secrets::lookup(keyring, dir, name).await.map(Value::from)
        });
        Ok(Value::Null)
    });
    add(host, weak, "http", send_http);
    add(host, weak, "socket", connect_socket);
    add(host, weak, "websocket", connect_websocket);
    add(host, weak, "spawn", spawn_process);
    // spawn_detached(argv): starts a program detached from the bar (bar.spawn); never waited on
    // by JS and not stopped with any owner. Its exit is reaped, its output dropped.
    host.add("spawn_detached", |args| {
        let argv = args.strings(0)?;
        if argv.is_empty() {
            return Err(HostError::invalid("spawn_detached: an empty command"));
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

// websocket(url, headers, protocols, token, callback): `open` with the connection's id, or `err`;
// then `message` with each message's text and `ended` on the same callback.
fn connect_websocket(b: &Rc<Bridge>, args: crate::engine::Args) -> Result<Value, HostError> {
    let Value::Object(headers) = args.get(1) else {
        return Err(HostError::invalid("websocket: headers is an object"));
    };
    let headers =
        headers.iter().filter_map(|(k, v)| Some((k.clone(), v.as_str()?.to_owned()))).collect();
    let to = websocket::Connect { url: args.string(0)?, headers, protocols: args.strings(2)? };
    let (token, callback) = (args.u32(3)?, args.u32(4)?);
    let (cancel, session) = (b.handles.cancellable(token), b.options.http.session().clone());
    let weak = Rc::downgrade(b);
    let id = b.handles.reserve();
    // The token drops the handshake as soon as the owner goes.
    b.spawn_call(callback, token, async move {
        let (on_message, on_end) = websocket_events(&weak, callback, id);
        let socket = WebSocket::connect(&session, to, on_message, on_end).await?;
        // Its owner may have gone as the connection came up; dropping it closes it.
        let bridge =
            weak.upgrade().filter(|_| !cancel.is_cancelled()).ok_or_else(HostError::cancelled)?;
        bridge.handles.put(id, Handle::WebSocket(socket));
        Ok(Value::object([("open", Value::from(id))]))
    });
    Ok(Value::Null)
}

// A connection's messages and end as deliveries; the end also forgets its handle.
fn websocket_events(
    weak: &Weak<Bridge>,
    callback: u32,
    id: u32,
) -> (impl Fn(String) + 'static, impl FnOnce(Option<String>) + 'static) {
    let (messages_to, end_to) = (weak.clone(), weak.clone());
    let on_message = move |text: String| {
        if let Some(bridge) = messages_to.upgrade() {
            bridge.deliver(Delivery::new(callback, "message", text));
        }
    };
    let on_end = move |error: Option<String>| {
        if let Some(bridge) = end_to.upgrade() {
            // Dropped later: the connection is still emitting the signal that called this.
            let handle = bridge.handles.forget(id);
            gtk::glib::idle_add_local_once(move || drop(handle));
            let payload = Value::object([("error", error.into())]);
            bridge.deliver(Delivery::new(callback, "ended", payload));
        }
    };
    (on_message, on_end)
}

// http({ method, url, headers, body, timeout, pick }, token, callback): `{ status, reason, headers,
// text, picked }`, for any status; `headers` maps lower-case names to values, repeats joined by
// `, `. `picked` (the JSON text) replaces `text` when a 2xx body was picked.
fn send_http(b: &Rc<Bridge>, args: crate::engine::Args) -> Result<Value, HostError> {
    let request = http_request(args.get(0))?;
    let session = b.options.http.clone();
    b.spawn_call(args.u32(2)?, args.u32(1)?, async move {
        let response = session.send(request).await?;
        Ok(Value::object([
            ("status", response.status.into()),
            ("reason", response.reason.into()),
            ("headers", header_object(response.headers)),
            ("text", response.text.into()),
            ("picked", response.picked.into()),
        ]))
    });
    Ok(Value::Null)
}

fn http_request(fields: &Value) -> Result<http::Request, HostError> {
    let text = |key| fields.get(key).as_str().map(String::from);
    let Value::Object(headers) = fields.get("headers") else {
        return Err(HostError::invalid("http: headers is an object"));
    };
    let headers =
        headers.iter().filter_map(|(k, v)| Some((k.clone(), v.as_str()?.to_owned()))).collect();
    let timeout = fields.get("timeout").as_f64().filter(|s| s.is_finite() && *s > 0.0);
    Ok(http::Request {
        method: text("method").ok_or_else(|| HostError::invalid("http: no method"))?,
        url: text("url").ok_or_else(|| HostError::invalid("http: no url"))?,
        headers,
        body: text("body"),
        timeout: Duration::from_secs_f64(
            timeout.ok_or_else(|| HostError::invalid("http: timeout"))?,
        ),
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

// socket(path, token, callback): `open` with the stream's id, or `err`; then `lines` and `ended`
// on the same callback.
fn connect_socket(b: &Rc<Bridge>, args: crate::engine::Args) -> Result<Value, HostError> {
    let (path, token, callback) = (args.string(0)?, args.u32(1)?, args.u32(2)?);
    let cancel = b.handles.cancellable(token);
    let weak = Rc::downgrade(b);
    let id = b.handles.reserve();
    b.spawn_call(callback, 0, async move {
        let (on_lines, on_end) = stream_events(&weak, callback, id);
        let stream = Stream::connect(&path, &cancel, on_lines, on_end).await?;
        // Its owner may have gone as the connection came up; dropping the stream closes it.
        let bridge =
            weak.upgrade().filter(|_| !cancel.is_cancelled()).ok_or_else(HostError::cancelled)?;
        bridge.handles.put(id, Handle::Stream(stream));
        Ok(Value::object([("open", Value::from(id))]))
    });
    Ok(Value::Null)
}

// spawn(argv, env, callback): the stream's id at once; `lines` and `ended` follow on the callback.
fn spawn_process(b: &Rc<Bridge>, args: crate::engine::Args) -> Result<Value, HostError> {
    let argv = args.strings(0)?;
    // GLib asserts on an empty argv.
    if argv.is_empty() {
        return Err(HostError::invalid("spawn: argv is empty"));
    }
    let Value::Object(fields) = args.get(1) else {
        return Err(HostError::invalid("spawn: env is an object"));
    };
    let env: Vec<(String, String)> =
        fields.iter().filter_map(|(k, v)| Some((k.clone(), v.as_str()?.to_owned()))).collect();
    let callback = args.u32(2)?;
    let id = b.handles.reserve();
    let (on_lines, on_end) = stream_events(&Rc::downgrade(b), callback, id);
    let stream = Stream::spawn(&argv, &env, on_lines, on_end)?;
    b.handles.put(id, Handle::Stream(stream));
    Ok(id.into())
}

// A stream's lines and end as deliveries; the end also forgets its handle.
fn stream_events(
    weak: &Weak<Bridge>,
    callback: u32,
    id: u32,
) -> (impl FnMut(String) + 'static, impl FnOnce(Ended) + 'static) {
    let (lines_to, end_to) = (weak.clone(), weak.clone());
    let on_lines = move |text: String| {
        if let Some(bridge) = lines_to.upgrade() {
            bridge.deliver(Delivery::new(callback, "lines", text));
        }
    };
    let on_end = move |ended: Ended| {
        if let Some(bridge) = end_to.upgrade() {
            // Dropped later: the stream is still running the future that called this.
            let handle = bridge.handles.forget(id);
            gtk::glib::idle_add_local_once(move || drop(handle));
            let payload =
                Value::object([("error", ended.error.into()), ("status", ended.status.into())]);
            bridge.deliver(Delivery::new(callback, "ended", payload));
        }
    };
    (on_lines, on_end)
}
