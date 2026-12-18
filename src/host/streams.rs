// Connections whose input arrives as lines: a Unix socket (`bar.socket`) or a child's stdout
// (`bar.process`). Reading is one future; writes go through a channel to a writer future, so they
// stay in order without a queue to manage. A child's end waits for both its output and its exit,
// so every line arrives before it.
use std::cell::Cell;
use std::ffi::OsStr;
use std::rc::Rc;
use std::time::Duration;

use futures_channel::mpsc;
use futures_util::StreamExt;
use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::lines::pump;

/// `GTK_THEME` as the bar was started with: the bar drops it for itself (theming.md) and gives it
/// back to the processes it starts.
pub static USER_GTK_THEME: std::sync::OnceLock<String> = std::sync::OnceLock::new();

/// A child's stdin: a pipe for `Stream::write` (`bar.process`), or empty, so a program that reads
/// stdin when it isn't a terminal (slurp, cat) doesn't wait on a pipe nothing writes to.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Stdin {
    Pipe,
    Empty,
}

/// How long `Stream::connect` waits for the socket to accept.
const CONNECT_TIMEOUT: Duration = Duration::from_secs(10);

/// How much of a child's stderr `Ended` keeps, in bytes: the end, where the error usually is.
const STDERR_KEPT: usize = 4096;

/// How a stream ended: a read error (`None` at end of input) and, for a child, its exit status
/// or 128 + the signal that ended it (127 when the program wasn't found) and its stderr's last
/// lines.
#[derive(Clone, Debug, PartialEq)]
pub struct Ended {
    pub error: Option<String>,
    pub status: Option<i32>,
    pub stderr: String,
}

/// An open stream. Dropping it closes it: reading stops, a child gets SIGTERM, and `on_end` is
/// not called.
pub struct Stream {
    writer: Option<mpsc::UnboundedSender<Vec<u8>>>,
    cancel: gio::Cancellable,
    process: Option<gio::Subprocess>,
    ended: Rc<Cell<bool>>,
}

impl Stream {
    /// Connects to the Unix socket at `path`.
    pub async fn connect(
        path: &str,
        cancel: &gio::Cancellable,
        on_lines: impl FnMut(String) + 'static,
        on_end: impl FnOnce(Ended) + 'static,
    ) -> Result<Self, glib::Error> {
        let connection = open_connection(path, cancel, CONNECT_TIMEOUT).await?;
        let stream = Self::open(Some(connection.output_stream()), None);
        let (ended, read_cancel) = (stream.ended.clone(), stream.cancel.clone());
        glib::spawn_future_local(async move {
            // The connection stays open while it's read.
            let input = connection.input_stream();
            let result = gio::CancellableFuture::new(pump(input, on_lines), read_cancel).await;
            finish(&ended, result, None, String::new(), on_end);
        });
        Ok(stream)
    }

    /// Starts `argv` (no shell) in the bar's environment with `env` on top. Its stderr is logged
    /// and its end kept for `Ended`; a program that isn't found ends at once with status 127.
    pub fn spawn(
        argv: &[String],
        env: &[(String, String)],
        stdin: Stdin,
        on_lines: impl FnMut(String) + 'static,
        on_end: impl FnOnce(Ended) + 'static,
    ) -> Result<Self, glib::Error> {
        let Some(program) = argv.first() else {
            return Err(glib::Error::new(gio::IOErrorEnum::InvalidArgument, "argv is empty"));
        };
        let argv_os = argv.iter().map(OsStr::new).collect::<Vec<_>>();
        let process = match launcher(env, stdin).spawn(&argv_os) {
            Ok(process) => process,
            Err(e) if is_not_found(&e) => return Ok(Self::not_found(program, on_end)),
            Err(e) => return Err(e),
        };
        let stream = Self::open(process.stdin_pipe(), Some(process.clone()));
        let (ended, cancel) = (stream.ended.clone(), stream.cancel.clone());
        let program = program.clone();
        glib::spawn_future_local(async move {
            let mut stderr = String::new();
            let output = process.stdout_pipe().expect("spawned with STDOUT_PIPE");
            let errors = process.stderr_pipe().expect("spawned with STDERR_PIPE");
            let read = gio::CancellableFuture::new(pump(output, on_lines), cancel.clone());
            let keep = |batch: String| keep_stderr(&program, &mut stderr, &batch);
            let read_errors = gio::CancellableFuture::new(pump(errors, keep), cancel.clone());
            let wait = gio::CancellableFuture::new(process.wait_future(), cancel.clone());
            let (result, _, waited) = futures_util::join!(read, read_errors, wait);
            let status = matches!(waited, Ok(Ok(_))).then(|| exit_status(&process));
            finish(&ended, result, status, stderr, on_end);
        });
        Ok(stream)
    }

    // A child that never started: it ends once the caller has its handle, as a shell's would.
    fn not_found(program: &str, on_end: impl FnOnce(Ended) + 'static) -> Self {
        let ended = Rc::new(Cell::new(false));
        let stderr = format!("{program}: not found");
        let end = ended.clone();
        glib::spawn_future_local(async move {
            finish(&end, Ok(Ok(())), Some(127), stderr, on_end);
        });
        Self { writer: None, cancel: gio::Cancellable::new(), process: None, ended }
    }

    // A stream writing to `output`, if it has one.
    fn open(output: Option<gio::OutputStream>, process: Option<gio::Subprocess>) -> Self {
        let cancel = gio::Cancellable::new();
        let ended = Rc::new(Cell::new(false));
        let Some(output) = output else {
            return Self { writer: None, cancel, process, ended };
        };
        let (writer, mut queue) = mpsc::unbounded::<Vec<u8>>();
        let write_cancel = cancel.clone();
        glib::spawn_future_local(async move {
            while let Some(bytes) = queue.next().await {
                let write = output.write_all_future(bytes, glib::Priority::DEFAULT);
                match gio::CancellableFuture::new(write, write_cancel.clone()).await {
                    Ok(Ok(_)) => {}
                    Ok(Err((_, e))) => return log::warn!("can't write: {e}"),
                    Err(_) => return,
                }
            }
        });
        Self { writer: Some(writer), cancel, process, ended }
    }

    /// Queues `text` to be written as it is, after what was queued before.
    pub fn write(&self, text: &str) {
        if let Some(writer) = &self.writer {
            let _ = writer.unbounded_send(text.as_bytes().to_vec());
        }
    }
}

// The connection to the socket at `path`, within `limit` and until `cancel`.
async fn open_connection(
    path: &str,
    cancel: &gio::Cancellable,
    limit: Duration,
) -> Result<gio::SocketConnection, glib::Error> {
    let address = gio::UnixSocketAddress::new(std::path::Path::new(path));
    let client = gio::SocketClient::new();
    let connect = gio::CancellableFuture::new(client.connect_future(&address), cancel.clone());
    // Timing out drops `connect`, which cancels the GIO operation, not the caller's token.
    glib::future_with_timeout(limit, connect)
        .await
        .map_err(|_| glib::Error::new(gio::IOErrorEnum::TimedOut, "connecting timed out"))?
        .map_err(|_| glib::Error::new(gio::IOErrorEnum::Cancelled, "cancelled"))?
}

impl Drop for Stream {
    fn drop(&mut self) {
        self.ended.set(true);
        self.writer.take();
        self.cancel.cancel();
        if let Some(process) = &self.process {
            process.send_signal(libc::SIGTERM);
        }
    }
}

// G_SPAWN_ERROR_NOENT, which glib-rs doesn't bind.
fn is_not_found(e: &glib::Error) -> bool {
    const SPAWN_ERROR_NOENT: i32 = 8;
    e.domain() == glib::Quark::from_str("g-exec-error-quark") && e.code() == SPAWN_ERROR_NOENT
}

// Without STDIN_PIPE (or STDIN_INHERIT), GIO gives the child /dev/null.
fn launcher(env: &[(String, String)], stdin: Stdin) -> gio::SubprocessLauncher {
    let output = gio::SubprocessFlags::STDOUT_PIPE | gio::SubprocessFlags::STDERR_PIPE;
    let launcher = gio::SubprocessLauncher::new(match stdin {
        Stdin::Pipe => output | gio::SubprocessFlags::STDIN_PIPE,
        Stdin::Empty => output,
    });
    if let Some(theme) = USER_GTK_THEME.get() {
        launcher.setenv("GTK_THEME", theme, true);
    }
    for (name, value) in env {
        launcher.setenv(name, value, true);
    }
    launcher
}

// Logs a batch of a child's stderr lines and adds it to `kept`, which keeps whole lines from the
// last STDERR_KEPT bytes, or the end of the last line when that alone is longer.
fn keep_stderr(program: &str, kept: &mut String, batch: &str) {
    for line in batch.lines() {
        log::info!(target: "process", "{program}: {line}");
    }
    if !kept.is_empty() {
        kept.push('\n');
    }
    kept.push_str(batch);
    if kept.len() > STDERR_KEPT {
        let mut cut = kept.len() - STDERR_KEPT;
        while !kept.is_char_boundary(cut) {
            cut += 1;
        }
        let start = kept[cut..].find('\n').map_or(cut, |i| cut + i + 1);
        kept.drain(..start);
    }
}

fn exit_status(process: &gio::Subprocess) -> i32 {
    if process.has_signaled() { 128 + process.term_sig() } else { process.exit_status() }
}

// Calls `on_end` once, unless the stream was closed first.
fn finish(
    ended: &Cell<bool>,
    result: Result<Result<(), glib::Error>, gio::Cancelled>,
    status: Option<i32>,
    stderr: String,
    on_end: impl FnOnce(Ended),
) {
    if ended.replace(true) {
        return;
    }
    let error = match result {
        Ok(Ok(())) => None,
        Ok(Err(e)) => Some(e.message().to_owned()),
        Err(_) => return,
    };
    on_end(Ended { error, status, stderr });
}

#[cfg(test)]
mod tests {
    use std::cell::RefCell;

    use super::*;
    use crate::testing::{on_main_context, run_until};

    #[test]
    fn a_child_s_lines_arrive_before_its_exit_status() {
        on_main_context(|| {
            let seen = Rc::new(RefCell::new(Vec::new()));
            let (lines, end) = (seen.clone(), seen.clone());
            let argv = ["sh", "-c", "printf 'a\\nb\\n'; exit 3"].map(String::from);
            let _stream = Stream::spawn(
                &argv,
                &[],
                Stdin::Empty,
                move |batch| lines.borrow_mut().push(batch),
                move |ended| end.borrow_mut().push(format!("{ended:?}")),
            )
            .unwrap();
            assert!(run_until(|| seen.borrow().len() == 2));
            assert_eq!(seen.borrow()[0], "a\nb");
            assert!(seen.borrow()[1].starts_with("Ended { error: None, status: Some(3)"));
        });
    }

    fn ended_of(argv: &[&str]) -> Ended {
        let seen = Rc::new(RefCell::new(None));
        let end = seen.clone();
        let argv: Vec<String> = argv.iter().map(|a| (*a).to_owned()).collect();
        let on_end = move |ended| *end.borrow_mut() = Some(ended);
        let _stream = Stream::spawn(&argv, &[], Stdin::Empty, |_| {}, on_end).unwrap();
        assert!(run_until(|| seen.borrow().is_some()));
        seen.take().unwrap()
    }

    #[test]
    fn connecting_gives_up_at_the_limit_and_leaves_the_callers_token_alone() {
        on_main_context(|| {
            let dir = crate::testing::temp_dir();
            let path = dir.path().join("s.sock");
            let _listener = std::os::unix::net::UnixListener::bind(&path).unwrap();
            let path = path.to_str().unwrap().to_owned();
            let cancel = gio::Cancellable::new();
            let result = Rc::new(RefCell::new(None));
            let slot = result.clone();
            let token = cancel.clone();
            glib::spawn_future_local(async move {
                let connected = open_connection(&path, &token, Duration::ZERO).await;
                *slot.borrow_mut() =
                    Some(connected.err().map(|e| e.matches(gio::IOErrorEnum::TimedOut)));
            });
            assert!(run_until(|| result.borrow().is_some()));
            assert_eq!(*result.borrow(), Some(Some(true)));
            assert!(!cancel.is_cancelled());
        });
    }

    #[test]
    fn connecting_stops_when_its_token_is_cancelled() {
        on_main_context(|| {
            let dir = crate::testing::temp_dir();
            let path = dir.path().join("s.sock");
            let _listener = std::os::unix::net::UnixListener::bind(&path).unwrap();
            let path = path.to_str().unwrap().to_owned();
            let cancel = gio::Cancellable::new();
            cancel.cancel();
            let result = Rc::new(RefCell::new(None));
            let slot = result.clone();
            glib::spawn_future_local(async move {
                let connected = open_connection(&path, &cancel, Duration::from_secs(10)).await;
                *slot.borrow_mut() =
                    Some(connected.err().map(|e| e.matches(gio::IOErrorEnum::Cancelled)));
            });
            assert!(run_until(|| result.borrow().is_some()));
            assert_eq!(*result.borrow(), Some(Some(true)));
        });
    }

    #[test]
    fn an_empty_argv_is_an_error_not_a_panic() {
        let spawned = Stream::spawn(&[], &[], Stdin::Empty, |_| {}, |_| {});
        assert!(spawned.is_err());
    }

    #[test]
    fn a_child_without_a_stdin_pipe_reads_an_empty_input() {
        on_main_context(|| {
            let ended = ended_of(&["sh", "-c", "cat; exit 4"]);
            assert_eq!(ended.status, Some(4), "cat saw the end of its input");
        });
    }

    #[test]
    fn a_child_s_stderr_ends_with_it() {
        on_main_context(|| {
            let ended = ended_of(&["sh", "-c", "echo one >&2; echo two >&2; exit 1"]);
            assert_eq!(ended, Ended { error: None, status: Some(1), stderr: "one\ntwo".into() });
        });
    }

    #[test]
    fn only_the_last_of_a_long_stderr_is_kept() {
        on_main_context(|| {
            let ended = ended_of(&["sh", "-c", "seq 1 5000 >&2"]);
            assert!(ended.stderr.len() <= STDERR_KEPT, "{}", ended.stderr.len());
            assert!(ended.stderr.ends_with("4999\n5000"));
        });
    }

    #[test]
    fn a_stderr_line_longer_than_what_is_kept_keeps_its_end() {
        let mut kept = String::new();
        keep_stderr("x", &mut kept, "short");
        keep_stderr("x", &mut kept, &format!("é{}end", "a".repeat(STDERR_KEPT)));
        assert_eq!(kept.len(), STDERR_KEPT);
        assert!(kept.ends_with("aend"));
    }

    #[test]
    fn a_missing_program_ends_with_127() {
        on_main_context(|| {
            let ended = ended_of(&["lunebar-no-such-program"]);
            let stderr = "lunebar-no-such-program: not found".to_owned();
            assert_eq!(ended, Ended { error: None, status: Some(127), stderr });
        });
    }

    #[test]
    fn writes_reach_the_child_in_order_with_its_environment() {
        on_main_context(|| {
            let seen = Rc::new(RefCell::new(String::new()));
            let lines = seen.clone();
            let argv = ["sh", "-c", "read a; read b; echo \"$b $a $X\""].map(String::from);
            let env = [("X".to_owned(), "1".to_owned())];
            let on_lines = move |b: String| lines.borrow_mut().push_str(&b);
            let stream = Stream::spawn(&argv, &env, Stdin::Pipe, on_lines, |_| {}).unwrap();
            stream.write("one\n");
            stream.write("two\n");
            assert!(run_until(|| !seen.borrow().is_empty()));
            assert_eq!(*seen.borrow(), "two one 1");
        });
    }

    #[test]
    fn closing_ends_without_calling_on_end() {
        on_main_context(|| {
            let called = Rc::new(Cell::new(false));
            let c = called.clone();
            let stream = Stream::spawn(
                &["sleep", "10"].map(String::from),
                &[],
                Stdin::Empty,
                |_| {},
                move |_| c.set(true),
            )
            .unwrap();
            drop(stream);
            crate::testing::spin(50);
            assert!(!called.get());
        });
    }

    #[test]
    fn closing_a_missing_program_ends_without_calling_on_end() {
        on_main_context(|| {
            let called = Rc::new(Cell::new(false));
            let c = called.clone();
            let argv = ["lunebar-no-such-program"].map(String::from);
            let stream =
                Stream::spawn(&argv, &[], Stdin::Empty, |_| {}, move |_| c.set(true)).unwrap();
            drop(stream);
            crate::testing::spin(50);
            assert!(!called.get());
        });
    }
}
