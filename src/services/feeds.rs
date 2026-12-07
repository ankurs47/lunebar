// A service's feeds (services.md, "Lifecycle"): each runs while anything holds a lease on it, and
// for a linger period after the last lease goes, so a reopened dropdown doesn't restart its work.
// The service hears each start and stop through its listener.
use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};
use std::time::{Duration, Instant};

use gtk::glib;

/// How long a feed runs on after its last reader, unless the service's options say otherwise.
pub const DEFAULT_LINGER: Duration = Duration::from_secs(10);

// How long a touch runs a feed at least: the time a write may take to be confirmed.
const MIN_TOUCH: Duration = Duration::from_secs(5);

type Listener = Box<dyn Fn(&'static str, bool)>;

#[derive(Default)]
struct Feed {
    leases: usize,
    running: bool,
    linger: Option<glib::SourceId>,
    /// Until when the last touch keeps it running, whatever leases come and go meanwhile.
    touched_until: Option<Instant>,
}

pub struct Feeds {
    names: Vec<&'static str>,
    feeds: RefCell<Vec<Feed>>,
    linger: Cell<Duration>,
    listener: RefCell<Option<Rc<Listener>>>,
    weak: Weak<Feeds>,
}

/// A reader's hold on a feed; dropping it releases the feed.
pub struct Lease {
    feeds: Weak<Feeds>,
    index: usize,
}

impl Drop for Lease {
    fn drop(&mut self) {
        if let Some(feeds) = self.feeds.upgrade() {
            feeds.release(self.index);
        }
    }
}

impl Feeds {
    pub fn new(names: Vec<&'static str>) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            feeds: RefCell::new(names.iter().map(|_| Feed::default()).collect()),
            names,
            linger: Cell::new(DEFAULT_LINGER),
            listener: RefCell::default(),
            weak: weak.clone(),
        })
    }

    /// `f(feed, running)` on each start and stop.
    pub fn listen(&self, f: impl Fn(&'static str, bool) + 'static) {
        *self.listener.borrow_mut() = Some(Rc::new(Box::new(f)));
    }

    pub fn set_linger(&self, linger: Duration) {
        self.linger.set(linger);
    }

    /// Each feed's name, state (`running`, `lingering` with no lease left, `stopped`) and leases,
    /// for `lunebar msg services`.
    pub fn describe(&self) -> Vec<(&'static str, &'static str, usize)> {
        let feeds = self.feeds.borrow();
        let state = |f: &Feed| match (f.running, f.leases) {
            (false, _) => "stopped",
            (true, 0) => "lingering",
            (true, _) => "running",
        };
        self.names.iter().zip(feeds.iter()).map(|(n, f)| (*n, state(f), f.leases)).collect()
    }

    pub fn running(&self, name: &str) -> bool {
        self.index(name).is_some_and(|i| self.feeds.borrow()[i].running)
    }

    /// Starts `name` if it isn't running and holds it until the lease is dropped; `None` for a
    /// feed the service doesn't have.
    pub fn acquire(&self, name: &str) -> Option<Lease> {
        let index = self.index(name)?;
        self.feeds.borrow_mut()[index].leases += 1;
        self.cancel_linger(index);
        self.start(index);
        Some(Lease { feeds: self.weak.clone(), index })
    }

    /// Runs `name` for one linger period, or keeps it running that long after its last lease: a
    /// read with no subscriber, a write. At least `MIN_TOUCH`, so a write's confirmation arrives
    /// even with `linger: 0`.
    pub fn touch(&self, name: &str) {
        let Some(index) = self.index(name) else { return };
        let until = Instant::now() + self.linger.get().max(MIN_TOUCH);
        self.feeds.borrow_mut()[index].touched_until = Some(until);
        self.start(index);
        if self.feeds.borrow()[index].leases == 0 {
            self.linger(index);
        }
    }

    fn index(&self, name: &str) -> Option<usize> {
        self.names.iter().position(|n| *n == name)
    }

    fn release(&self, index: usize) {
        let left = {
            let mut feeds = self.feeds.borrow_mut();
            feeds[index].leases = feeds[index].leases.saturating_sub(1);
            feeds[index].leases
        };
        if left == 0 {
            self.linger(index);
        }
    }

    fn start(&self, index: usize) {
        if !self.feeds.borrow()[index].running {
            self.feeds.borrow_mut()[index].running = true;
            self.notify(index, true);
        }
    }

    fn stop(&self, index: usize) {
        self.feeds.borrow_mut()[index].linger = None;
        if self.feeds.borrow()[index].running {
            self.feeds.borrow_mut()[index].running = false;
            self.notify(index, false);
        }
    }

    // Stops the feed after the linger period or what's left of the last touch, whichever is
    // longer; at once when both are over.
    fn linger(&self, index: usize) {
        let touched = self.feeds.borrow()[index].touched_until;
        let left = touched.map_or(Duration::ZERO, |t| t.saturating_duration_since(Instant::now()));
        self.stop_after(index, self.linger.get().max(left));
    }

    fn stop_after(&self, index: usize, linger: Duration) {
        self.cancel_linger(index);
        if linger.is_zero() {
            return self.stop(index);
        }
        let weak = self.weak.clone();
        let source = glib::timeout_add_local_once(linger, move || {
            if let Some(feeds) = weak.upgrade() {
                feeds.stop(index);
            }
        });
        self.feeds.borrow_mut()[index].linger = Some(source);
    }

    fn cancel_linger(&self, index: usize) {
        if let Some(source) = self.feeds.borrow_mut()[index].linger.take() {
            source.remove();
        }
    }

    // Called outside every borrow: the listener may acquire or touch feeds.
    fn notify(&self, index: usize, running: bool) {
        let listener = self.listener.borrow().clone();
        if let Some(listener) = listener {
            listener(self.names[index], running);
        }
    }
}

impl Drop for Feeds {
    fn drop(&mut self) {
        for feed in self.feeds.get_mut() {
            if let Some(source) = feed.linger.take() {
                source.remove();
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::{on_main_context, run_until};

    type Log = Rc<RefCell<Vec<(&'static str, bool)>>>;

    fn recorded(linger: Duration) -> (Rc<Feeds>, Log) {
        let feeds = Feeds::new(vec!["a", "b"]);
        feeds.set_linger(linger);
        let log = Rc::new(RefCell::new(Vec::new()));
        let sink = log.clone();
        feeds.listen(move |name, running| sink.borrow_mut().push((name, running)));
        (feeds, log)
    }

    #[test]
    fn a_feed_runs_while_leased_and_stops_with_the_last_lease() {
        let (feeds, log) = recorded(Duration::ZERO);
        let first = feeds.acquire("a").expect("a feed");
        let second = feeds.acquire("a").expect("a feed");
        assert!(feeds.running("a") && !feeds.running("b"));
        drop(first);
        assert!(feeds.running("a"));
        drop(second);
        assert!(!feeds.running("a"));
        assert_eq!(*log.borrow(), [("a", true), ("a", false)]);
        assert!(feeds.acquire("nope").is_none());
    }

    #[test]
    fn described_as_running_lingering_or_stopped() {
        on_main_context(|| {
            let (feeds, _) = recorded(Duration::from_secs(60));
            let lease = feeds.acquire("a");
            assert_eq!(feeds.describe(), [("a", "running", 1), ("b", "stopped", 0)]);
            drop(lease);
            assert_eq!(feeds.describe(), [("a", "lingering", 0), ("b", "stopped", 0)]);
        });
    }

    #[test]
    fn a_feed_lingers_and_a_new_lease_keeps_it() {
        on_main_context(|| {
            let (feeds, log) = recorded(Duration::from_millis(20));
            drop(feeds.acquire("a"));
            assert!(feeds.running("a"), "lingers");
            let lease = feeds.acquire("a");
            std::thread::sleep(Duration::from_millis(40));
            glib::MainContext::default().iteration(false);
            assert!(feeds.running("a"), "the new lease cancelled the linger");
            drop(lease);
            assert!(run_until(|| !feeds.running("a")));
            assert_eq!(*log.borrow(), [("a", true), ("a", false)]);
        });
    }

    #[test]
    fn a_touch_runs_a_feed_for_a_while_even_without_linger() {
        on_main_context(|| {
            let (feeds, _) = recorded(Duration::ZERO);
            feeds.touch("b");
            glib::MainContext::default().iteration(false);
            assert!(feeds.running("b"), "long enough for a write's confirmation");
            drop(feeds.acquire("b"));
            assert!(feeds.running("b"), "a lease coming and going doesn't cut the touch short");
            drop(feeds.acquire("a"));
            assert!(!feeds.running("a"), "an untouched feed stops with its last lease");
        });
    }
}
