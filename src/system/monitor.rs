// The real svc.system backend. While a feed runs it reads every `interval` on the thread pool, one
// read at a time; a start reads twice 250 ms apart, so CPU usage (a change between readings) shows
// at once. Starting after a stop clears the history, so a gap isn't drawn as continuous. Disks are
// read every 30 s while `details` runs; stopping keeps the last values and drops replies still out.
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
    /// The timer ticks every interval, past a start's quick second read.
    repeating: Cell<bool>,
    /// Bumped on each start and stop: replies for an older one are dropped.
    generation: Cell<u64>,
    reading: Cell<bool>,
    last: RefCell<Option<Reading>>,
    disks_read: Cell<Option<Instant>>,
    /// A reading asked for the model: it doesn't change, and ARM has none to find again.
    model_read: Cell<bool>,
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
            repeating: Cell::default(),
            generation: Cell::default(),
            reading: Cell::default(),
            last: RefCell::default(),
            disks_read: Cell::default(),
            model_read: Cell::default(),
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
        self.repeating.set(false);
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
        self.repeating.set(true);
        let weak = self.weak.clone();
        self.timer.every(self.interval.get(), move || {
            if let Some(m) = weak.upgrade() {
                m.tick();
            }
        });
    }

    // The last reading goes too: a start mustn't compare against one from before the stop.
    fn stop(&self) {
        self.timer.stop();
        self.repeating.set(false);
        self.generation.set(self.generation.get() + 1);
        self.reading.set(false);
        self.last.replace(None);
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
            model: !self.model_read.get(),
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
        self.model_read.set(true);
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
        // Reading after a stop: the history would join across the gap. While any feed runs every
        // tick reads the CPU, so a feed added to a running one keeps it.
        if !any(old) {
            self.snapshot.borrow_mut().cpu_history.clear();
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
        // During a start's quick second read the new interval applies once it's done.
        if self.repeating.get() {
            self.repeat();
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::on_main_context;

    const TOTALS: Follow = Follow { totals: true, details: false, processes: false };
    const BOTH: Follow = Follow { totals: true, details: true, processes: false };

    fn with_history(m: &Monitor) {
        m.snapshot.borrow_mut().cpu_history = vec![1.0, 2.0];
    }

    #[test]
    fn the_history_is_cleared_after_a_stop_only() {
        on_main_context(|| {
            let m = Monitor::new();
            with_history(&m);
            m.follow(TOTALS);
            assert!(m.snapshot().cpu_history.is_empty(), "started from stopped");
            with_history(&m);
            m.follow(BOTH);
            assert_eq!(m.snapshot().cpu_history.len(), 2, "a feed added to a running one");
            m.follow(Follow::default());
            assert!(m.last.borrow().is_none() && !m.timer.is_pending());
        });
    }

    #[test]
    fn an_interval_set_while_starting_keeps_the_quick_second_read() {
        on_main_context(|| {
            let m = Monitor::new();
            m.follow(TOTALS);
            m.set_interval(Duration::from_secs(5));
            assert!(!m.repeating.get(), "the 250 ms read still comes first");
            m.follow(Follow::default());
        });
    }
}
