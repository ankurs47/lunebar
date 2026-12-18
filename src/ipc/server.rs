// The bar's end of the socket: accepts connections on the main loop with GIO's async APIs, reads
// one request line (within 1 s), and writes the answer's reply line.
use std::future::Future;
use std::path::{Path, PathBuf};
use std::pin::Pin;
use std::rc::Rc;
use std::time::Duration;

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::protocol::{Reply, Request, reply_line};

const REQUEST_TIMEOUT: Duration = Duration::from_secs(1);
const REPLY_TIMEOUT: Duration = Duration::from_secs(5);
// Under the client's own 15 s wait for the reply.
const ANSWER_TIMEOUT: Duration = Duration::from_secs(10);
const MAX_REQUEST: usize = 64 * 1024;

pub type Answer = Rc<dyn Fn(Request) -> Pin<Box<dyn Future<Output = Reply>>>>;
/// Called once each reply is written (or given up on): where `quit` takes effect.
pub type Replied = Rc<dyn Fn()>;

/// The listening socket; it stops and removes its file when dropped.
pub struct Server {
    service: gio::SocketService,
    path: PathBuf,
}

impl Server {
    /// Listens on `path`, replacing a stale socket file (the caller holds the instance lock), and
    /// answers each request with `answer`, calling `replied` after each reply.
    pub fn bind(path: &Path, answer: Answer, replied: Replied) -> Result<Self, glib::Error> {
        let _ = std::fs::remove_file(path);
        let service = gio::SocketService::new();
        service.add_address(
            &gio::UnixSocketAddress::new(path),
            gio::SocketType::Stream,
            gio::SocketProtocol::Default,
            None::<&glib::Object>,
        )?;
        // Only the user may connect, even when LUNEBAR_SOCKET puts it in a shared folder.
        if let Err(e) = restrict_to_user(path) {
            service.stop();
            service.close();
            let _ = std::fs::remove_file(path);
            return Err(e);
        }
        service.connect_incoming(move |_, connection, _| {
            let (answer, replied, connection) =
                (answer.clone(), replied.clone(), connection.clone());
            glib::spawn_future_local(async move {
                serve(connection, answer).await;
                replied();
            });
            true
        });
        service.start();
        Ok(Self { service, path: path.to_owned() })
    }
}

fn restrict_to_user(path: &Path) -> Result<(), glib::Error> {
    use std::os::unix::fs::PermissionsExt;
    std::fs::set_permissions(path, std::fs::Permissions::from_mode(0o600)).map_err(|e| {
        glib::Error::new(gio::IOErrorEnum::PermissionDenied, &format!("{}: {e}", path.display()))
    })
}

impl Drop for Server {
    fn drop(&mut self) {
        self.service.stop();
        self.service.close();
        let _ = std::fs::remove_file(&self.path);
    }
}

async fn serve(connection: gio::SocketConnection, answer: Answer) {
    let read = read_request(&connection);
    let reply = match glib::future_with_timeout(REQUEST_TIMEOUT, read).await {
        Ok(Ok(request)) => within(ANSWER_TIMEOUT, answer(request)).await,
        Ok(Err(e)) => Err(e),
        Err(_) => Err("no request within 1 s".into()),
    };
    // A client that stops reading is dropped, not waited on; dropping the futures cancels their
    // GIO operations, and dropping the connection closes it.
    let output = connection.output_stream();
    let write = output.write_all_future(reply_line(&reply).into_bytes(), glib::Priority::DEFAULT);
    let _ = glib::future_with_timeout(REPLY_TIMEOUT, write).await;
    let close = connection.close_future(glib::Priority::DEFAULT);
    let _ = glib::future_with_timeout(REPLY_TIMEOUT, close).await;
}

// A handler that never settles is cut off, so its client gets an error before its own timeout. Not
// `host::within`: that is bound to the engine's error type, and ipc must not depend on host.
async fn within(limit: Duration, answer: impl Future<Output = Reply>) -> Reply {
    glib::future_with_timeout(limit, answer)
        .await
        .unwrap_or_else(|_| Err(format!("no answer within {} s", limit.as_secs_f32())))
}

// Reads up to the first newline, refusing a request that reaches MAX_REQUEST bytes without one (the
// chunk holding the newline may carry it a little past).
async fn read_request(connection: &gio::SocketConnection) -> Result<Request, String> {
    let input = connection.input_stream();
    let mut bytes = Vec::new();
    let mut buffer = vec![0u8; 4096];
    loop {
        let n;
        (buffer, n) = input
            .read_future(buffer, glib::Priority::DEFAULT)
            .await
            .map_err(|(_, e)| format!("couldn't read the request: {e}"))?;
        bytes.extend_from_slice(&buffer[..n]);
        // Only the new bytes can hold the first newline.
        let complete = buffer[..n].contains(&b'\n');
        if n == 0 || complete {
            break;
        }
        if bytes.len() > MAX_REQUEST {
            return Err(format!("the request is over {MAX_REQUEST} bytes"));
        }
    }
    let line = bytes.split(|b| *b == b'\n').next().unwrap_or_default();
    if line.is_empty() {
        return Err("empty request".into());
    }
    Request::parse(std::str::from_utf8(line).map_err(|_| "the request isn't UTF-8".to_owned())?)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::ipc::client;
    use crate::testing::{on_main_context, run_until, temp_dir};
    use std::sync::{Arc, Mutex};

    // Sends `request` from another thread, as `lunebar msg` would, and runs the main loop until
    // the reply comes.
    fn exchange(path: &Path, request: Request) -> Result<Reply, client::Failure> {
        let got = Arc::new(Mutex::new(None));
        let (slot, path) = (got.clone(), path.to_owned());
        std::thread::spawn(move || {
            *slot.lock().unwrap() = Some(client::send(&path, &request));
        });
        assert!(run_until(|| got.lock().unwrap().is_some()));
        got.lock().unwrap().take().unwrap()
    }

    #[test]
    fn answers_each_request_and_removes_its_socket_when_dropped() {
        on_main_context(|| {
            let dir = temp_dir();
            let path = dir.path().join("bar.sock");
            let answer: Answer = Rc::new(|request: Request| {
                Box::pin(async move {
                    match request.command.as_str() {
                        "echo" => Ok(serde_json::Value::Array(request.args)),
                        other => Err(format!("unknown command '{other}'")),
                    }
                })
            });
            let replies = Rc::new(std::cell::Cell::new(0));
            let counted = replies.clone();
            let replied: Replied = Rc::new(move || counted.set(counted.get() + 1));
            let server = Server::bind(&path, answer, replied).unwrap();
            let echo = Request::new("echo", vec!["a".into(), 2.into()]);
            assert_eq!(exchange(&path, echo), Ok(Ok(serde_json::json!(["a", 2]))));
            let nope = Request::parse(r#"{"command":"nope"}"#).unwrap();
            assert_eq!(exchange(&path, nope), Ok(Err("unknown command 'nope'".into())));
            assert!(run_until(|| replies.get() == 2));
            drop(server);
            assert!(!path.exists());
        });
    }

    // Writes `bytes` raw, then reads the reply line, on another thread.
    fn raw(path: &Path, bytes: Vec<u8>) -> String {
        use std::io::{BufRead, BufReader, Write};
        let got = Arc::new(Mutex::new(None));
        let (slot, path) = (got.clone(), path.to_owned());
        std::thread::spawn(move || {
            let mut stream = std::os::unix::net::UnixStream::connect(path).unwrap();
            let _ = stream.write_all(&bytes);
            let mut line = String::new();
            let _ = BufReader::new(stream).read_line(&mut line);
            *slot.lock().unwrap() = Some(line);
        });
        assert!(run_until(|| got.lock().unwrap().is_some()));
        got.lock().unwrap().take().unwrap()
    }

    #[test]
    fn the_socket_is_the_users_and_bad_requests_get_errors() {
        use std::os::unix::fs::PermissionsExt;
        on_main_context(|| {
            let dir = temp_dir();
            let path = dir.path().join("bar.sock");
            let answer: Answer = Rc::new(|_| Box::pin(async { Ok(serde_json::Value::Null) }));
            let _server = Server::bind(&path, answer, Rc::new(|| {})).unwrap();
            assert_eq!(std::fs::metadata(&path).unwrap().permissions().mode() & 0o777, 0o600);
            assert!(raw(&path, vec![b'x'; MAX_REQUEST + 8192]).contains("is over"));
            assert!(raw(&path, b"\n".to_vec()).contains("empty request"));
            assert!(raw(&path, Vec::new()).contains("no request within 1 s"));
        });
    }

    #[test]
    fn a_handler_that_never_settles_is_cut_off() {
        on_main_context(|| {
            let done = Rc::new(std::cell::RefCell::new(None));
            let slot = done.clone();
            glib::spawn_future_local(async move {
                let never = std::future::pending::<Reply>();
                *slot.borrow_mut() = Some(within(Duration::from_millis(20), never).await);
            });
            assert!(run_until(|| done.borrow().is_some()));
            assert!(done.borrow().as_ref().unwrap().as_ref().unwrap_err().contains("no answer"));
        });
    }

    #[test]
    fn no_bar_listening_is_its_own_failure() {
        let dir = temp_dir();
        let request = Request::parse(r#"{"command":"info"}"#).unwrap();
        let result = client::send(&dir.path().join("none.sock"), &request);
        assert!(matches!(result, Err(client::Failure::NoBar(_))));
    }
}
