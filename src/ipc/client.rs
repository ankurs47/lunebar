// The client side of `lunebar msg`: send one request, wait for the reply (ipc.md, "Socket and
// protocol"), and print it as text. It touches neither GTK nor the JS engine.
use std::io::{Read, Write};
use std::os::unix::net::UnixStream;
use std::path::Path;
use std::time::{Duration, Instant};

use serde_json::Value as Json;

use super::protocol::{Reply, Request, parse_reply};

const WRITE_TIMEOUT: Duration = Duration::from_secs(5);
const REPLY_TIMEOUT: Duration = Duration::from_secs(15);

/// Why no reply came.
#[derive(Debug, PartialEq)]
pub enum Failure {
    /// Nothing listens on the socket.
    NoBar(String),
    /// The bar was reached but the exchange failed.
    Broken(String),
}

/// Sends `request` to the bar listening on `socket` and returns its reply.
pub fn send(socket: &Path, request: &Request) -> Result<Reply, Failure> {
    send_within(socket, request, WRITE_TIMEOUT + REPLY_TIMEOUT)
}

/// Like `send`, but the whole exchange, from the write to the end of the reply line, ends by
/// `limit` from now (to the millisecond).
pub fn send_within(socket: &Path, request: &Request, limit: Duration) -> Result<Reply, Failure> {
    let stream = UnixStream::connect(socket)
        .map_err(|e| Failure::NoBar(format!("no bar is running ({}: {e})", socket.display())))?;
    exchange(stream, request, Instant::now() + limit)
        .map_err(|e| Failure::Broken(format!("talking to the bar: {e}")))
}

/// Asks the bar listening on `socket`, if any, to reload: after `lunebar secret` changes a secret
/// its config read. `Ok(false)` when no bar is running.
pub fn reload_if_running(socket: &Path) -> Result<bool, String> {
    match send(socket, &Request::new("reload", vec![])) {
        Ok(Ok(_)) => Ok(true),
        Err(Failure::NoBar(_)) => Ok(false),
        Ok(Err(e)) | Err(Failure::Broken(e)) => Err(e),
    }
}

// Waits at most `cap` and not past `deadline`; a zero timeout is an error for a socket, so the
// shortest wait is a millisecond.
fn wait_for(cap: Duration, deadline: Instant) -> Option<Duration> {
    Some(cap.min(deadline.saturating_duration_since(Instant::now())).max(Duration::from_millis(1)))
}

fn exchange(
    mut stream: UnixStream,
    request: &Request,
    deadline: Instant,
) -> std::io::Result<Reply> {
    stream.set_write_timeout(wait_for(WRITE_TIMEOUT, deadline))?;
    stream.write_all(request.to_line().as_bytes())?;
    let line = read_line(&mut stream, deadline)?;
    if line.is_empty() {
        return Err(std::io::Error::other("it closed the connection without replying"));
    }
    parse_reply(&line).map_err(std::io::Error::other)
}

// Reads up to the first newline, resetting the read timeout to what's left before each read, so
// a reply that arrives in pieces still ends by `deadline`.
fn read_line(stream: &mut UnixStream, deadline: Instant) -> std::io::Result<String> {
    let mut bytes = Vec::new();
    let mut chunk = [0u8; 4096];
    loop {
        stream.set_read_timeout(wait_for(REPLY_TIMEOUT, deadline))?;
        let n = stream.read(&mut chunk)?;
        bytes.extend_from_slice(&chunk[..n]);
        if n == 0 || chunk[..n].contains(&b'\n') {
            return String::from_utf8(bytes).map_err(std::io::Error::other);
        }
        if Instant::now() > deadline {
            return Err(std::io::ErrorKind::TimedOut.into());
        }
    }
}

/// A successful reply's result as `lunebar msg` prints it for `request`, without `--json`.
pub fn text(request: &Request, result: &Json) -> String {
    match (request.command.as_str(), result) {
        ("outputs", Json::Array(outputs)) => outputs_table(outputs),
        ("services", Json::Array(services)) => services_table(services),
        ("info", Json::Object(fields)) => {
            fields.iter().map(|(k, v)| format!("{k}: {}", inline(v))).collect::<Vec<_>>().join("\n")
        }
        // `call` with no name: the handlers' names.
        ("call", Json::Array(names)) if request.args.is_empty() => {
            names.iter().map(inline).collect::<Vec<_>>().join("\n")
        }
        _ => plain(result),
    }
}

// What a handler returns (ipc.md, "Custom commands"): a string as is, nothing for null, anything
// else as JSON.
fn plain(result: &Json) -> String {
    match result {
        Json::Null => String::new(),
        Json::String(s) => s.clone(),
        other => other.to_string(),
    }
}

fn inline(value: &Json) -> String {
    match value {
        Json::String(s) => s.clone(),
        Json::Null => "-".into(),
        Json::Array(items) => items.iter().map(inline).collect::<Vec<_>>().join(", "),
        other => other.to_string(),
    }
}

fn outputs_table(outputs: &[Json]) -> String {
    let rows = outputs.iter().map(|o| {
        let bars: Vec<String> = o["bars"]
            .as_array()
            .into_iter()
            .flatten()
            .map(|b| {
                let hidden = if b["visible"] == Json::Bool(false) { " (hidden)" } else { "" };
                format!("{}{hidden}", inline(&b["name"]))
            })
            .collect();
        let bars = if bars.is_empty() { "-".into() } else { bars.join(", ") };
        ["connector", "make", "model", "description"]
            .map(|k| inline(&o[k]))
            .into_iter()
            .chain([bars])
            .collect()
    });
    table(&["CONNECTOR", "MAKE", "MODEL", "DESCRIPTION", "BARS"], rows)
}

fn services_table(services: &[Json]) -> String {
    let rows = services.iter().flat_map(|s| {
        let feeds = s["feeds"].as_array().cloned().unwrap_or_default();
        let name = inline(&s["name"]);
        let subscribers = inline(&s["subscribers"]);
        let error = last_error(&s["last_error"]);
        // The service's error goes on its first row only.
        let row = move |(i, feed): (usize, &Json)| {
            vec![
                name.clone(),
                inline(&feed["name"]),
                inline(&feed["state"]),
                inline(&feed["readers"]),
                subscribers.clone(),
                if i == 0 { error.clone() } else { "-".into() },
            ]
        };
        if feeds.is_empty() {
            vec![row((0, &serde_json::json!({})))]
        } else {
            feeds.iter().enumerate().map(row).collect()
        }
    });
    table(&["SERVICE", "FEED", "STATE", "READERS", "SUBSCRIBERS", "LAST ERROR"], rows)
}

/// How much of a service's last error a table cell shows; `--json` has all of it.
const ERROR_CELL: usize = 60;

fn last_error(error: &Json) -> String {
    let text = inline(&error["text"]);
    if text.chars().count() <= ERROR_CELL {
        return text;
    }
    let shown: String = text.chars().take(ERROR_CELL - 1).collect();
    format!("{shown}…")
}

fn table(header: &[&str], rows: impl Iterator<Item = Vec<String>>) -> String {
    let mut lines: Vec<Vec<String>> = vec![header.iter().map(|h| (*h).to_owned()).collect()];
    lines.extend(rows);
    let widths: Vec<usize> = (0..header.len())
        .map(|i| lines.iter().map(|l| l.get(i).map_or(0, |c| c.chars().count())).max().unwrap_or(0))
        .collect();
    lines
        .iter()
        .map(|line| {
            let cells = line.iter().zip(&widths).map(|(c, w)| format!("{c:<w$}"));
            cells.collect::<Vec<_>>().join("  ").trim_end().to_owned()
        })
        .collect::<Vec<_>>()
        .join("\n")
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::ipc::protocol::reply_line;
    use serde_json::json;
    use std::io::{BufRead, BufReader};

    fn request(command: &str, args: &[&str]) -> Request {
        Request::new(command, args.iter().map(|a| Json::from(*a)).collect())
    }

    #[test]
    fn a_silent_bar_is_given_up_on_at_the_limit() {
        let dir = crate::testing::temp_dir();
        let path = dir.path().join("silent.sock");
        let _listener = std::os::unix::net::UnixListener::bind(&path).unwrap();
        let started = std::time::Instant::now();
        let result = send_within(&path, &request("info", &[]), Duration::from_millis(100));
        assert!(matches!(result, Err(Failure::Broken(_))));
        assert!(started.elapsed() < Duration::from_secs(5));
    }

    fn text(command: &str, result: &Json) -> String {
        super::text(&request(command, &[]), result)
    }

    #[test]
    fn a_handlers_strings_print_as_is_null_as_nothing_and_the_rest_as_json() {
        let call = request("call", &["vpn"]);
        assert_eq!(super::text(&call, &json!("on")), "on");
        assert_eq!(super::text(&call, &Json::Null), "");
        assert_eq!(super::text(&call, &json!([1, 2])), "[1,2]");
        assert_eq!(super::text(&call, &json!(["a", "b"])), r#"["a","b"]"#);
        assert_eq!(super::text(&call, &json!([])), "[]");
        assert_eq!(super::text(&call, &json!({"a": 1})), r#"{"a":1}"#);
    }

    #[test]
    fn call_with_no_name_lists_the_handlers_one_per_line() {
        assert_eq!(text("call", &json!(["theme", "vpn"])), "theme\nvpn");
        assert_eq!(text("call", &json!([])), "");
    }

    #[test]
    fn info_prints_as_key_value_lines() {
        let info = json!({"version": "0.1.0", "pid": 7, "caps": ["blur", "workspaces"]});
        assert_eq!(text("info", &info), "version: 0.1.0\npid: 7\ncaps: blur, workspaces");
    }

    #[test]
    fn outputs_print_as_a_table() {
        let outputs = json!([{
            "connector": "DP-1", "make": "Dell", "model": "U2720Q", "description": "Dell U2720Q",
            "bars": [{"name": "main", "visible": true}, {"name": "side", "visible": false}],
        }]);
        assert_eq!(
            text("outputs", &outputs),
            "CONNECTOR  MAKE  MODEL   DESCRIPTION  BARS\n\
             DP-1       Dell  U2720Q  Dell U2720Q  main, side (hidden)"
        );
    }

    #[test]
    fn services_print_a_row_per_feed() {
        let services = json!([{
            "name": "compositor", "subscribers": 2,
            "feeds": [{"name": "workspaces", "state": "running", "readers": 1}],
        }]);
        assert_eq!(
            text("services", &services),
            "SERVICE     FEED        STATE    READERS  SUBSCRIBERS  LAST ERROR\n\
             compositor  workspaces  running  1        2            -"
        );
    }

    #[test]
    fn a_services_last_error_is_on_its_first_row_and_cut_to_fit() {
        let long = "init.js:3: Error: ".to_owned() + &"x".repeat(80);
        let services = json!([{
            "name": "station", "subscribers": null,
            "last_error": {"at": 1, "text": long},
            "feeds": [
                {"name": "a", "state": "running", "readers": 1},
                {"name": "b", "state": "stopped", "readers": 0},
            ],
        }]);
        let table = text("services", &services);
        let rows: Vec<&str> = table.lines().collect();
        assert!(rows[1].contains("init.js:3: Error: xxx") && rows[1].ends_with('…'), "{table}");
        assert!(rows[2].ends_with(" -"), "{table}");
    }

    // A bar that answers one request with `reply`; joins to the request it got.
    fn fake_bar(socket: &Path, reply: Reply) -> std::thread::JoinHandle<String> {
        let listener = std::os::unix::net::UnixListener::bind(socket).expect("bind");
        std::thread::spawn(move || {
            let (stream, _) = listener.accept().expect("accept");
            let mut line = String::new();
            BufReader::new(&stream).read_line(&mut line).expect("read");
            (&stream).write_all(reply_line(&reply).as_bytes()).expect("write");
            line
        })
    }

    #[test]
    fn reload_if_running_asks_a_running_bar_and_passes_its_error_on() {
        let dir = crate::testing::temp_dir();
        let socket = dir.path().join("ok.sock");
        let bar = fake_bar(&socket, Ok(Json::Null));
        assert_eq!(reload_if_running(&socket), Ok(true));
        let sent = Request::parse(&bar.join().expect("the bar")).expect("a request");
        assert_eq!((sent.command.as_str(), sent.args.len()), ("reload", 0));

        let socket = dir.path().join("bad.sock");
        let bar = fake_bar(&socket, Err("init.js: SyntaxError".into()));
        assert_eq!(reload_if_running(&socket), Err("init.js: SyntaxError".into()));
        bar.join().expect("the bar");
    }

    #[test]
    fn reload_if_running_is_nothing_without_a_bar() {
        let dir = crate::testing::temp_dir();
        assert_eq!(reload_if_running(&dir.path().join("none.sock")), Ok(false));
    }
}
