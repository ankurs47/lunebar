// Watching and reading files: config reload (#28), stylesheets and `bar.watch.file`.
use std::cell::{Cell, RefCell};
use std::collections::{BTreeSet, HashMap};
use std::io;
use std::path::{Path, PathBuf};
use std::rc::{Rc, Weak};
use std::time::{Duration, Instant};

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::{pick, pool};
use crate::engine::HostError;

/// Long enough to cover one save (a write in parts, or a rename over the file), short enough to
/// feel immediate.
pub const SETTLE: Duration = Duration::from_millis(80);

/// Reports changes to a set of files, including ones that don't exist yet, each once after its
/// events settle.
pub struct FileWatch {
    inner: Rc<Inner>,
}

struct Inner {
    monitors: RefCell<HashMap<PathBuf, gio::FileMonitor>>,
    pending: RefCell<BTreeSet<PathBuf>>,
    timer: RefCell<Option<glib::SourceId>>,
    // Events before this are the tail of a save already handled (cancel_pending).
    quiet_until: Cell<Option<Instant>>,
    on_change: Box<dyn Fn(Vec<PathBuf>)>,
}

impl FileWatch {
    pub fn new(on_change: impl Fn(Vec<PathBuf>) + 'static) -> Self {
        let inner = Rc::new(Inner {
            monitors: RefCell::default(),
            pending: RefCell::default(),
            timer: RefCell::default(),
            quiet_until: Cell::default(),
            on_change: Box::new(on_change),
        });
        Self { inner }
    }

    /// Watches exactly `paths`: new ones start, ones no longer listed stop.
    pub fn watch<P: AsRef<Path>>(&self, paths: impl IntoIterator<Item = P>) {
        let wanted: BTreeSet<PathBuf> = paths.into_iter().map(|p| p.as_ref().to_owned()).collect();
        self.inner.monitors.borrow_mut().retain(|path, monitor| {
            let keep = wanted.contains(path);
            if !keep {
                monitor.cancel();
            }
            keep
        });
        for path in wanted {
            if !self.inner.monitors.borrow().contains_key(&path) {
                self.add(path);
            }
        }
    }

    /// Forgets changes not yet reported, and the events that trail them for one settle period:
    /// whoever reloads now has seen them. GIO sends a save's last event a little after the write.
    pub fn cancel_pending(&self) {
        if let Some(timer) = self.inner.timer.borrow_mut().take() {
            timer.remove();
        }
        self.inner.pending.borrow_mut().clear();
        self.inner.quiet_until.set(Some(Instant::now() + SETTLE));
    }

    pub fn watched(&self) -> Vec<PathBuf> {
        self.inner.monitors.borrow().keys().cloned().collect()
    }

    fn add(&self, path: PathBuf) {
        let monitor = match gio::File::for_path(&path)
            .monitor_file(gio::FileMonitorFlags::WATCH_MOVES, gio::Cancellable::NONE)
        {
            Ok(monitor) => monitor,
            Err(e) => return log::warn!("can't watch {}: {e}", path.display()),
        };
        let weak = Rc::downgrade(&self.inner);
        let reported = path.clone();
        monitor.connect_changed(move |_, _, _, event| {
            if event != gio::FileMonitorEvent::AttributeChanged
                && let Some(inner) = weak.upgrade()
            {
                inner.saw(reported.clone(), &weak);
            }
        });
        self.inner.monitors.borrow_mut().insert(path, monitor);
    }
}

impl Inner {
    // An event for `path`: (re)start the settle timer.
    fn saw(&self, path: PathBuf, weak: &Weak<Inner>) {
        if self.quiet_until.get().is_some_and(|until| Instant::now() < until) {
            return;
        }
        self.pending.borrow_mut().insert(path);
        if let Some(timer) = self.timer.borrow_mut().take() {
            timer.remove();
        }
        let weak = weak.clone();
        let timer = glib::timeout_add_local_once(SETTLE, move || {
            if let Some(inner) = weak.upgrade() {
                inner.timer.borrow_mut().take();
                let paths = std::mem::take(&mut *inner.pending.borrow_mut());
                (inner.on_change)(paths.into_iter().collect());
            }
        });
        *self.timer.borrow_mut() = Some(timer);
    }
}

impl Drop for FileWatch {
    fn drop(&mut self) {
        if let Some(timer) = self.inner.timer.borrow_mut().take() {
            timer.remove();
        }
        for (_, monitor) in self.inner.monitors.borrow_mut().drain() {
            monitor.cancel();
        }
    }
}

/// The contents of `path` on the pool, or `None` when it doesn't exist; with `pick`, reduced by that
/// jq program in the same job.
pub async fn read(
    path: PathBuf,
    pick_program: Option<String>,
) -> Result<Option<String>, HostError> {
    let read = pool::run(move || read_now(&path, pick_program.as_deref())).await;
    read.map_err(|_| HostError::failed("reading the file panicked"))?
}

fn read_now(path: &Path, pick_program: Option<&str>) -> Result<Option<String>, HostError> {
    let bytes = match std::fs::read(path) {
        Ok(bytes) => bytes,
        Err(e) if e.kind() == io::ErrorKind::NotFound => return Ok(None),
        Err(e) => return Err(HostError::failed(format!("can't read {}: {e}", path.display()))),
    };
    match pick_program {
        Some(program) => pick::apply(program, &bytes).map(Some),
        None => Ok(Some(String::from_utf8_lossy(&bytes).into_owned())),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::{TempDir, on_main_context, run_until};

    #[test]
    fn a_save_is_reported_once_after_it_settles() {
        on_main_context(|| {
            let dir = TempDir::new();
            let file = dir.path().join("style.css");
            let changes = Rc::new(RefCell::new(Vec::new()));
            let sink = changes.clone();
            let watch = FileWatch::new(move |paths| sink.borrow_mut().push(paths));
            watch.watch([&file]);
            std::fs::write(&file, "a").unwrap();
            std::fs::write(&file, "ab").unwrap();
            assert!(run_until(|| !changes.borrow().is_empty()));
            assert_eq!(*changes.borrow(), [vec![file]]);
        });
    }

    #[test]
    fn cancelled_changes_are_not_reported() {
        on_main_context(|| {
            let dir = TempDir::new();
            let file = dir.path().join("init.js");
            let changes = Rc::new(RefCell::new(Vec::new()));
            let sink = changes.clone();
            let watch = FileWatch::new(move |paths| sink.borrow_mut().push(paths));
            watch.watch([&file]);
            std::fs::write(&file, "a").unwrap();
            assert!(run_until(|| watch.inner.timer.borrow().is_some()), "the save was seen");
            watch.cancel_pending();
            let until = Instant::now() + SETTLE * 3;
            run_until(|| Instant::now() > until || !changes.borrow().is_empty());
            assert!(changes.borrow().is_empty(), "nothing reported");
        });
    }

    #[test]
    fn unlisted_paths_stop() {
        on_main_context(|| {
            let dir = TempDir::new();
            let watch = FileWatch::new(|_| {});
            watch.watch([dir.path().join("a")]);
            assert_eq!(watch.watched().len(), 1);
            watch.watch(Vec::<PathBuf>::new());
            assert!(watch.watched().is_empty());
        });
    }

    #[test]
    fn reads_missing_plain_and_picked() {
        let dir = TempDir::new();
        let file = dir.path().join("data.json");
        let ctx = glib::MainContext::new();
        assert_eq!(ctx.block_on(read(file.clone(), None)), Ok(None));
        std::fs::write(&file, r#"{"n":1}"#).unwrap();
        assert_eq!(ctx.block_on(read(file.clone(), None)).unwrap().as_deref(), Some(r#"{"n":1}"#));
        assert_eq!(ctx.block_on(read(file, Some(".n".into()))).unwrap().as_deref(), Some("1"));
    }
}
