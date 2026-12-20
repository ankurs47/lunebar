// Fakes and helpers for tests (architecture.md, "Fakes live in src/testing/").
use std::panic::{self, AssertUnwindSafe};
use std::sync::mpsc::{Sender, channel};
use std::sync::{LazyLock, Mutex};
use std::time::{Duration, Instant};

use gtk::glib;

pub use tempfile::TempDir;

pub mod bluez;
pub mod geoclue;
pub mod notifications;
pub mod profile_calls;
pub mod sysfs;
pub mod typedefs;

/// A fresh folder, removed with everything in it when dropped.
pub fn temp_dir() -> TempDir {
    tempfile::Builder::new().prefix("lunebar-test-").tempdir().expect("a temp folder")
}

type Job = Box<dyn FnOnce() + Send>;

/// Runs `test` on the one thread that owns GLib's default main context, where `*_local` sources
/// and futures attach. libtest runs each test on a thread of its own, and a source left by one
/// test must not be polled from another. A panic in `test` fails the caller.
pub fn on_main_context<R: Send + 'static>(test: impl FnOnce() -> R + Send + 'static) -> R {
    // Outside the LazyLock below: a panic in its setup would poison it for every later test.
    crate::headless::require();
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

pub use crate::fakes::bus::PrivateBus;

/// A new client connection to `bus`.
pub fn connect(bus: &PrivateBus) -> gtk::gio::DBusConnection {
    glib::MainContext::default().block_on(bus.connect()).expect("a connection to the private bus")
}

/// Returns once the bus has handled everything `connection` sent before, such as a signal
/// subscription's match rule: a signal another connection sends after it is then routed to it.
pub fn round_trip(connection: &gtk::gio::DBusConnection) {
    let get_id = connection.call_future(
        Some("org.freedesktop.DBus"),
        "/org/freedesktop/DBus",
        "org.freedesktop.DBus",
        "GetId",
        None,
        None,
        gtk::gio::DBusCallFlags::NONE,
        5000,
    );
    glib::MainContext::default().block_on(get_id).expect("the bus answers");
}

/// Runs `n` rounds of the default main context without waiting: what's ready, runs.
pub fn spin(n: usize) {
    let ctx = glib::MainContext::default();
    for _ in 0..n {
        ctx.iteration(false);
    }
}

/// The result of a future that's ready when first polled.
pub fn settled<T>(future: impl Future<Output = T>) -> T {
    futures_util::FutureExt::now_or_never(std::pin::pin!(future)).expect("settled at once")
}

/// `future`'s result, polled while the default main context runs; fails after 5 s. Holds the
/// context meanwhile: gio's futures are only polled by its owner.
pub fn block_on<T>(future: impl Future<Output = T>) -> T {
    let context = glib::MainContext::default();
    let _owned = context.acquire().expect("the main context");
    let mut future = std::pin::pin!(future);
    let mut out = None;
    let done = run_until(|| {
        out = futures_util::FutureExt::now_or_never(future.as_mut());
        out.is_some()
    });
    assert!(done, "the future finished within 5 s");
    out.expect("finished")
}

/// An environment of `pairs`, for code given its environment as a lookup.
pub fn env<'a>(pairs: &'a [(&str, &str)]) -> impl Fn(&str) -> Option<String> + 'a {
    |name| pairs.iter().find(|(k, _)| *k == name).map(|(_, v)| (*v).to_owned())
}

/// Runs the ignored test at `path` (`module::tests::name`) in a child process with `env` added,
/// for what is per process (the system bus); asserts that it ran and passed.
pub fn run_child_test(path: &str, env: &[(&str, &str)]) {
    let output = std::process::Command::new(std::env::current_exe().expect("the test binary"))
        .args(["--exact", path, "--ignored", "--test-threads=1"])
        .envs(env.iter().copied())
        .output()
        .expect("the child test runs");
    let stdout = String::from_utf8_lossy(&output.stdout);
    assert!(output.status.success(), "the child test: {}\n{stdout}", output.status);
    assert!(stdout.contains("test result: ok. 1 passed"), "{path} didn't run:\n{stdout}");
}

/// A system bus address that leads nowhere, for `run_child_test`.
pub const NO_SYSTEM_BUS: (&str, &str) =
    ("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent/lunebar-test-bus");

/// A property map, as D-Bus carries one.
pub fn props(entries: &[(&str, glib::Variant)]) -> crate::dbus::Props {
    entries.iter().map(|(k, v)| ((*k).to_owned(), v.clone())).collect()
}

/// An object path as a variant.
pub fn object_path(path: &str) -> glib::Variant {
    use glib::variant::ToVariant;
    glib::variant::ObjectPath::try_from(path).expect("an object path").to_variant()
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

/// Runs what is ready on the main context, such as a task or an idle callback: not timers that
/// aren't due.
pub fn turn() {
    let context = glib::MainContext::default();
    while context.iteration(false) {}
}

/// Runs the main context for `time`: to show a timer didn't fire or a task was stopped, which
/// nothing else says. Prefer `turn` or `run_until` for something that should happen.
pub fn run_for(time: Duration) {
    let end = Instant::now() + time;
    run_until(|| Instant::now() > end);
}
