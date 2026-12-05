// Connections whose input arrives as lines: a Unix socket (`bar.socket`) or a child's stdout
// (`bar.process`). Reading is one future; writes go through a channel to a writer future, so they
// stay in order without a queue to manage. A child's end waits for both its output and its exit,
// so every line arrives before it.
use std::cell::Cell;
use std::ffi::OsStr;
use std::rc::Rc;

use futures_channel::mpsc;
use futures_util::StreamExt;
use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::lines::pump;

const SIGTERM: i32 = 15;

/// `GTK_THEME` as the bar was started with: the bar drops it for itself (theming.md) and gives it
/// back to the processes it starts.
pub static USER_GTK_THEME: std::sync::OnceLock<String> = std::sync::OnceLock::new();

/// How a stream ended: a read error (`None` at end of input) and, for a child, its exit status
/// or 128 + the signal that ended it.
#[derive(Clone, Debug, PartialEq)]
pub struct Ended {
    pub error: Option<String>,
    pub status: Option<i32>,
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
        let address = gio::UnixSocketAddress::new(std::path::Path::new(path));
        let connect = gio::SocketClient::new().connect_future(&address);
        let connection = gio::CancellableFuture::new(connect, cancel.clone())
            .await
            .map_err(|_| glib::Error::new(gio::IOErrorEnum::Cancelled, "cancelled"))??;
        let stream = Self::open(connection.output_stream(), None);
        let (ended, read_cancel) = (stream.ended.clone(), stream.cancel.clone());
        glib::spawn_future_local(async move {
            // The connection stays open while it's read.
            let input = connection.input_stream();
            let result = gio::CancellableFuture::new(pump(input, on_lines), read_cancel).await;
            finish(&ended, result, None, on_end);
        });
        Ok(stream)
    }

    /// Starts `argv` (no shell) in the bar's environment with `env` on top.
    pub fn spawn(
        argv: &[String],
        env: &[(String, String)],
        on_lines: impl FnMut(String) + 'static,
        on_end: impl FnOnce(Ended) + 'static,
    ) -> Result<Self, glib::Error> {
        let launcher = gio::SubprocessLauncher::new(
            gio::SubprocessFlags::STDIN_PIPE | gio::SubprocessFlags::STDOUT_PIPE,
        );
        if let Some(theme) = USER_GTK_THEME.get() {
            launcher.setenv("GTK_THEME", theme, true);
        }
        for (name, value) in env {
            launcher.setenv(name, value, true);
        }
        let argv: Vec<&OsStr> = argv.iter().map(OsStr::new).collect();
        let process = launcher.spawn(&argv)?;
        let input = process.stdout_pipe().expect("spawned with STDOUT_PIPE");
        let stream = Self::open(
            process.stdin_pipe().expect("spawned with STDIN_PIPE"),
            Some(process.clone()),
        );
        let (ended, cancel) = (stream.ended.clone(), stream.cancel.clone());
        glib::spawn_future_local(async move {
            let read = gio::CancellableFuture::new(pump(input, on_lines), cancel);
            let (result, waited) = futures_util::join!(read, process.wait_future());
            let status = waited.is_ok().then(|| exit_status(&process));
            finish(&ended, result, status, on_end);
        });
        Ok(stream)
    }

    fn open(output: gio::OutputStream, process: Option<gio::Subprocess>) -> Self {
        let (writer, mut queue) = mpsc::unbounded::<Vec<u8>>();
        let cancel = gio::Cancellable::new();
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
        Self { writer: Some(writer), cancel, process, ended: Rc::new(Cell::new(false)) }
    }

    /// Queues `text` to be written as it is, after what was queued before.
    pub fn write(&self, text: &str) {
        if let Some(writer) = &self.writer {
            let _ = writer.unbounded_send(text.as_bytes().to_vec());
        }
    }

    pub fn process_id(&self) -> Option<String> {
        self.process.as_ref().and_then(|p| p.identifier()).map(Into::into)
    }
}

impl Drop for Stream {
    fn drop(&mut self) {
        self.ended.set(true);
        self.writer.take();
        self.cancel.cancel();
        if let Some(process) = &self.process {
            process.send_signal(SIGTERM);
        }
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
    on_end(Ended { error, status });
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
                move |batch| lines.borrow_mut().push(batch),
                move |ended| end.borrow_mut().push(format!("{ended:?}")),
            )
            .unwrap();
            assert!(run_until(|| seen.borrow().len() == 2));
            assert_eq!(*seen.borrow(), ["a\nb", "Ended { error: None, status: Some(3) }"]);
        });
    }

    #[test]
    fn writes_reach_the_child_in_order_with_its_environment() {
        on_main_context(|| {
            let seen = Rc::new(RefCell::new(String::new()));
            let lines = seen.clone();
            let argv = ["sh", "-c", "read a; read b; echo \"$b $a $X\""].map(String::from);
            let env = [("X".to_owned(), "1".to_owned())];
            let stream =
                Stream::spawn(&argv, &env, move |b| lines.borrow_mut().push_str(&b), |_| {})
                    .unwrap();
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
                |_| {},
                move |_| c.set(true),
            )
            .unwrap();
            drop(stream);
            let ctx = glib::MainContext::default();
            for _ in 0..50 {
                ctx.iteration(false);
            }
            assert!(!called.get());
        });
    }
}
