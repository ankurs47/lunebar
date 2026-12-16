// The real svc.system backend. While a feed runs it reads every `interval` on the thread pool, one
// read at a time; a start reads twice 250 ms apart, so CPU usage (a change between readings) shows
// at once. Starting `totals` clears the history, so a gap isn't drawn as continuous. Disks are read
// every 30 s while `details` runs; stopping keeps the last values and drops replies still out.
use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};
use std::time::{Duration, Instant};

use gtk::glib;

use super::reading::{self, Reading, Units, Wanted};
use super::{Backend, Follow, Snapshot};
use crate::guard::Timer;
use crate::host::pool;
use crate::source::{Notifier, Source};

const DEFAULT_INTERVAL: Duration = Duration::from_secs(2);
const SECOND_READ: Duration = Duration::from_millis(250);
const DISK_PERIOD: Duration = Duration::from_secs(30);

pub struct Monitor {
    follow: Cell<Follow>,
    interval: Cell<Duration>,
    timer: Timer,
    /// Bumped on each start and stop: replies for an older one are dropped.
    generation: Cell<u64>,
    reading: Cell<bool>,
    last: RefCell<Option<Reading>>,
    disks_read: Cell<Option<Instant>>,
    units: Units,
    snapshot: RefCell<Snapshot>,
    notifier: Notifier,
    weak: Weak<Monitor>,
}

impl Monitor {
    pub fn new() -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            follow: Cell::default(),
            interval: Cell::new(DEFAULT_INTERVAL),
            timer: Timer::default(),
            generation: Cell::default(),
            reading: Cell::default(),
            last: RefCell::default(),
            disks_read: Cell::default(),
            units: Units {
                ticks_per_second: procfs::ticks_per_second(),
                page: procfs::page_size(),
            },
            snapshot: RefCell::default(),
            notifier: Notifier::default(),
            weak: weak.clone(),
        })
    }

    // Reads now and again shortly, then every interval.
    fn start(&self) {
        self.generation.set(self.generation.get() + 1);
        self.reading.set(false);
        self.tick();
        let weak = self.weak.clone();
        self.timer.once(SECOND_READ, move || {
            if let Some(m) = weak.upgrade() {
                m.tick();
                m.repeat();
            }
        });
    }

    fn repeat(&self) {
        let weak = self.weak.clone();
        self.timer.every(self.interval.get(), move || {
            if let Some(m) = weak.upgrade() {
                m.tick();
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
        let (weak, generation, wanted) = (self.weak.clone(), self.generation.get(), self.wanted());
        glib::spawn_future_local(async move {
            let result = pool::run(move || reading::read(wanted)).await;
            let Some(m) = weak.upgrade() else { return };
            match result {
                Ok(now) => m.read(generation, now),
                // A read that panicked (a parser on odd input) frees the next tick.
                Err(e) => {
                    log::warn!(target: "system", "a reading failed: {e}");
                    m.failed(generation);
                }
            }
        });
    }

    fn failed(&self, generation: u64) {
        if generation == self.generation.get() {
            self.reading.set(false);
        }
    }

    fn wanted(&self) -> Wanted {
        let follow = self.follow.get();
        let disks_due = self.disks_read.get().is_none_or(|at| at.elapsed() >= DISK_PERIOD);
        Wanted {
            cores: follow.details,
            disks: follow.details && disks_due,
            processes: follow.processes,
            model: self.snapshot.borrow().cpu_model.is_none(),
        }
    }

    fn read(&self, generation: u64, now: Reading) {
        if generation != self.generation.get() {
            return;
        }
        self.reading.set(false);
        if now.disks.is_some() {
            self.disks_read.set(Some(now.at));
        }
        let before = self.last.replace(None);
        reading::update(&mut self.snapshot.borrow_mut(), before.as_ref(), &now, self.units);
        self.last.replace(Some(now));
        self.notifier.notify();
    }
}

impl Source for Monitor {
    type Snapshot = Snapshot;
    type Follow = Follow;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.notifier.listen(on_change);
    }

    fn follow(&self, follow: Follow) {
        let old = self.follow.replace(follow);
        if follow == old {
            return;
        }
        let any = |f: Follow| f.totals || f.details || f.processes;
        if !any(follow) {
            return self.stop();
        }
        if follow.totals && !old.totals {
            self.snapshot.borrow_mut().cpu_history.clear();
            self.last.replace(None);
        }
        // A feed added reads at once, a dropdown opening wants its values now; one dropped waits.
        let added = (follow.details && !old.details) || (follow.processes && !old.processes);
        if !any(old) || added {
            self.start();
        }
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.borrow().clone()
    }
}

impl Backend for Monitor {
    fn set_interval(&self, every: Duration) {
        self.interval.set(every);
        if self.timer.is_pending() {
            self.repeat();
        }
    }
}
