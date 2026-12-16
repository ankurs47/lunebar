// The real sensors backend: while followed, hwmon is read every `interval` on the thread pool, one
// read at a time. Stopping keeps the last readings and drops a reply still out.
use std::cell::{Cell, RefCell};
use std::path::Path;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::glib;

use super::{Backend, Snapshot, hwmon};
use crate::guard::Timer;
use crate::host::pool;
use crate::source::{Notifier, Source};

const DEFAULT_INTERVAL: Duration = Duration::from_secs(2);
const ROOT: &str = "/sys/class/hwmon";

pub struct Chips {
    following: Cell<bool>,
    interval: Cell<Duration>,
    timer: Timer,
    /// Bumped on each start and stop: a reply for an older one is dropped.
    generation: Cell<u64>,
    reading: Cell<bool>,
    snapshot: RefCell<Snapshot>,
    notifier: Notifier,
    weak: Weak<Chips>,
}

impl Chips {
    pub fn new() -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            following: Cell::default(),
            interval: Cell::new(DEFAULT_INTERVAL),
            timer: Timer::default(),
            generation: Cell::default(),
            reading: Cell::default(),
            snapshot: RefCell::default(),
            notifier: Notifier::default(),
            weak: weak.clone(),
        })
    }

    fn start(&self) {
        self.generation.set(self.generation.get() + 1);
        self.reading.set(false);
        self.tick();
        let weak = self.weak.clone();
        self.timer.every(self.interval.get(), move || {
            if let Some(c) = weak.upgrade() {
                c.tick();
            }
        });
    }

    fn stop(&self) {
        self.timer.stop();
        self.generation.set(self.generation.get() + 1);
        self.reading.set(false);
    }

    fn tick(&self) {
        if self.reading.replace(true) {
            return;
        }
        let (weak, generation) = (self.weak.clone(), self.generation.get());
        glib::spawn_future_local(async move {
            let result = pool::run(|| hwmon::read(Path::new(ROOT))).await;
            let Some(c) = weak.upgrade() else { return };
            if generation != c.generation.get() {
                return;
            }
            c.reading.set(false);
            match result {
                Ok(readings) => c.read(Snapshot { readings }),
                Err(e) => log::warn!(target: "sensors", "a reading failed: {e}"),
            }
        });
    }

    fn read(&self, snapshot: Snapshot) {
        if *self.snapshot.borrow() != snapshot {
            self.snapshot.replace(snapshot);
            self.notifier.notify();
        }
    }
}

impl Source for Chips {
    type Snapshot = Snapshot;
    type Follow = bool;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.notifier.listen(on_change);
    }

    fn follow(&self, follow: bool) {
        match (self.following.replace(follow), follow) {
            (false, true) => self.start(),
            (true, false) => self.stop(),
            _ => {}
        }
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.borrow().clone()
    }
}

impl Backend for Chips {
    fn set_interval(&self, every: Duration) {
        self.interval.set(every);
        if self.following.get() {
            self.start();
        }
    }
}
