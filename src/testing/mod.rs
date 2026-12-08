// Fakes and helpers for tests (architecture.md, "Fakes live in src/testing/").
use std::panic::{self, AssertUnwindSafe};
use std::sync::mpsc::{Sender, channel};
use std::sync::{LazyLock, Mutex};
use std::time::{Duration, Instant};

use gtk::glib;

pub use tempfile::TempDir;

/// A fresh folder, removed with everything in it when dropped.
pub fn temp_dir() -> TempDir {
    tempfile::Builder::new().prefix("lunebar-test-").tempdir().expect("a temp folder")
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

pub use crate::host::fake_bus::PrivateBus;

/// A new client connection to `bus`.
pub fn connect(bus: &PrivateBus) -> gtk::gio::DBusConnection {
    glib::MainContext::default().block_on(bus.connect()).expect("a connection to the private bus")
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
