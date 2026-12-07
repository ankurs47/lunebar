// Fakes and helpers for tests (architecture.md, "Fakes live in src/testing/").
use std::panic::{self, AssertUnwindSafe};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::mpsc::{Sender, channel};
use std::sync::{LazyLock, Mutex};
use std::time::{Duration, Instant};

use gtk::glib;

/// A fresh folder, removed with everything in it when dropped.
pub struct TempDir(PathBuf);

impl TempDir {
    pub fn new() -> Self {
        static NEXT: AtomicU32 = AtomicU32::new(0);
        let n = NEXT.fetch_add(1, Ordering::Relaxed);
        let path = std::env::temp_dir().join(format!("lunebar-test-{}-{n}", std::process::id()));
        std::fs::create_dir_all(&path).expect("a temp folder");
        Self(path)
    }

    pub fn path(&self) -> &Path {
        &self.0
    }
}

impl Default for TempDir {
    fn default() -> Self {
        Self::new()
    }
}

impl Drop for TempDir {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.0);
    }
}

type Job = Box<dyn FnOnce() + Send>;

/// Runs `test` on the one thread that owns GLib's default main context, where `*_local` sources
/// and futures attach. libtest runs each test on a thread of its own, and a source left by one
/// test must not be polled from another. A panic in `test` fails the caller.
pub fn on_main_context<R: Send + 'static>(test: impl FnOnce() -> R + Send + 'static) -> R {
    static RUNNER: LazyLock<Mutex<Sender<Job>>> = LazyLock::new(|| {
        let (sender, jobs) = channel::<Job>();
        std::thread::Builder::new()
            .name("glib-tests".into())
            .spawn(move || jobs.into_iter().for_each(|job| job()))
            .expect("a test thread");
        Mutex::new(sender)
    });
    let (done, result) = channel();
    let job: Job = Box::new(move || {
        let _ = done.send(panic::catch_unwind(AssertUnwindSafe(test)));
    });
    RUNNER.lock().unwrap_or_else(|e| e.into_inner()).send(job).expect("the test thread runs");
    match result.recv().expect("the job reports back") {
        Ok(value) => value,
        Err(payload) => panic::resume_unwind(payload),
    }
}

/// A private session bus from `dbus-daemon`, stopped when dropped. Nothing in the process's
/// environment points at it: connections are made to its address.
pub struct PrivateBus {
    daemon: std::process::Child,
    address: String,
}

impl PrivateBus {
    /// `None` when `dbus-daemon` can't be run.
    pub fn start() -> Option<Self> {
        use std::io::BufRead;
        let mut daemon = std::process::Command::new("dbus-daemon")
            .args(["--session", "--nofork", "--print-address=1"])
            .stdout(std::process::Stdio::piped())
            .spawn()
            .ok()?;
        let mut address = String::new();
        let read =
            daemon.stdout.take().map(|out| std::io::BufReader::new(out).read_line(&mut address));
        // Made first, so a daemon that never printed its address is stopped and reaped.
        let bus = Self { daemon, address: address.trim().to_owned() };
        (matches!(read, Some(Ok(_))) && !bus.address.is_empty()).then_some(bus)
    }

    /// A new connection to the bus, as a client.
    pub fn connect(&self) -> gtk::gio::DBusConnection {
        use gtk::gio;
        let flags = gio::DBusConnectionFlags::AUTHENTICATION_CLIENT
            | gio::DBusConnectionFlags::MESSAGE_BUS_CONNECTION;
        gio::DBusConnection::for_address_sync(&self.address, flags, None, gio::Cancellable::NONE)
            .expect("a connection to the private bus")
    }
}

impl Drop for PrivateBus {
    fn drop(&mut self) {
        let _ = self.daemon.kill();
        let _ = self.daemon.wait();
    }
}

/// Runs the default main context until `done()` holds, for at most 5 s; whether it did.
pub fn run_until(mut done: impl FnMut() -> bool) -> bool {
    let ctx = glib::MainContext::default();
    let deadline = Instant::now() + Duration::from_secs(5);
    while !done() {
        if Instant::now() > deadline {
            return false;
        }
        if !ctx.iteration(false) {
            std::thread::sleep(Duration::from_millis(1));
        }
    }
    true
}
