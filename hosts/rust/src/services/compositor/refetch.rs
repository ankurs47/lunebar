// Keeps a backend's lists up to date from an event stream plus snapshots: events that can't be
// applied in place fetch a new snapshot. One fetch runs at a time; an event during it fetches once
// more after it, so the last snapshot is never older than the last event. Hyprland and Sway share
// it; each supplies how to fetch, set and publish a snapshot.
use std::cell::Cell;
use std::rc::{Rc, Weak};

use futures_util::future::LocalBoxFuture;
use gtk::glib;

/// What a backend gives the refetch loop.
pub trait Refetch: 'static {
    /// The backend's name, for logs.
    const BACKEND: &'static str;
    type Snapshot;

    fn refetcher(&self) -> &Refetcher;

    /// Fetches a snapshot. The future holds nothing of `self`, so the loop can't keep it alive.
    fn fetch(&self) -> LocalBoxFuture<'static, Result<Self::Snapshot, String>>;

    /// Makes `snapshot` the state the in-place events apply to.
    fn set(&self, snapshot: Self::Snapshot);

    /// Puts the state in the lists.
    fn publish(&self);
}

/// The loop's flags: whether a fetch runs, and whether an event came since it began.
pub struct Refetcher {
    fetching: Cell<bool>,
    stale: Cell<bool>,
}

impl Default for Refetcher {
    // Until the first snapshot a fetch is due, so events before it only make it stale.
    fn default() -> Self {
        Self { fetching: Cell::new(true), stale: Cell::new(false) }
    }
}

/// Fetches and publishes the first snapshot, then whatever events made stale meanwhile.
pub async fn first_snapshot<S: Refetch>(source: &Rc<S>) -> Result<(), String> {
    let snapshot = source.fetch().await;
    source.refetcher().fetching.set(false);
    source.set(snapshot?);
    source.publish();
    if source.refetcher().stale.take() {
        refresh(source);
    }
    Ok(())
}

/// After a batch of events: `changed` if some applied in place, `needs_snapshot` if some can only
/// be shown by a new snapshot. A fetch already running began before these events, so it doesn't
/// show them: either kind makes it stale.
pub fn events_applied<S: Refetch>(source: &Rc<S>, changed: bool, needs_snapshot: bool) {
    if changed {
        source.publish();
    }
    if needs_snapshot || (changed && source.refetcher().fetching.get()) {
        refresh(source);
    }
}

/// Fetches a snapshot, or another after the one running.
pub fn refresh<S: Refetch>(source: &Rc<S>) {
    let refetcher = source.refetcher();
    if refetcher.fetching.replace(true) {
        return refetcher.stale.set(true);
    }
    glib::spawn_future_local(refetch(Rc::downgrade(source)));
}

// Fetches until no event came during the last fetch, failed or not. A failure with no event since
// waits for the next one, so a compositor that keeps failing isn't asked in a loop.
async fn refetch<S: Refetch>(source: Weak<S>) {
    loop {
        let Some(fetching) = source.upgrade().map(|s| {
            s.refetcher().stale.set(false);
            s.fetch()
        }) else {
            return;
        };
        let snapshot = fetching.await;
        let Some(source) = source.upgrade() else { return };
        match snapshot {
            Ok(snapshot) => {
                source.set(snapshot);
                source.publish();
            }
            Err(e) => log::warn!(target: "compositor", "{}: {e}", S::BACKEND),
        }
        if !source.refetcher().stale.get() {
            return source.refetcher().fetching.set(false);
        }
    }
}

#[cfg(test)]
mod tests {
    use std::cell::RefCell;

    use futures_channel::oneshot;

    use super::*;
    use crate::testing::{on_main_context, spin};

    // Each fetch waits for the test to answer it.
    #[derive(Default)]
    struct Fake {
        refetcher: Refetcher,
        waiting: RefCell<Vec<oneshot::Sender<Result<u32, String>>>>,
        fetches: Cell<usize>,
        set: RefCell<Vec<u32>>,
        published: Cell<usize>,
    }

    impl Refetch for Fake {
        const BACKEND: &'static str = "fake";
        type Snapshot = u32;

        fn refetcher(&self) -> &Refetcher {
            &self.refetcher
        }

        fn fetch(&self) -> LocalBoxFuture<'static, Result<u32, String>> {
            self.fetches.set(self.fetches.get() + 1);
            let (answer, answered) = oneshot::channel();
            self.waiting.borrow_mut().push(answer);
            Box::pin(async move { answered.await.unwrap_or_else(|_| Err("dropped".into())) })
        }

        fn set(&self, snapshot: u32) {
            self.set.borrow_mut().push(snapshot);
        }

        fn publish(&self) {
            self.published.set(self.published.get() + 1);
        }
    }

    impl Fake {
        // Answers the oldest fetch still waiting.
        fn answer(&self, reply: Result<u32, String>) {
            let _ = self.waiting.borrow_mut().remove(0).send(reply);
            spin(10);
        }
    }

    // Starts the fetch `refresh` spawns.
    fn refreshed(fake: &Rc<Fake>) {
        refresh(fake);
        spin(10);
    }

    // A fake whose first snapshot is in, so no fetch runs.
    fn ready() -> Rc<Fake> {
        let fake = Rc::new(Fake::default());
        let first = fake.clone();
        glib::spawn_future_local(async move { _ = first_snapshot(&first).await });
        spin(10);
        fake.answer(Ok(1));
        fake
    }

    #[test]
    fn the_first_snapshot_is_set_and_published() {
        on_main_context(|| {
            let fake = ready();
            assert_eq!((fake.set.borrow().clone(), fake.published.get()), (vec![1], 1));
            assert_eq!(fake.fetches.get(), 1);
        });
    }

    #[test]
    fn events_before_the_first_snapshot_fetch_once_more_after_it() {
        on_main_context(|| {
            let fake = Rc::new(Fake::default());
            let first = fake.clone();
            glib::spawn_future_local(async move { _ = first_snapshot(&first).await });
            spin(10);
            events_applied(&fake, false, true);
            assert_eq!(fake.fetches.get(), 1, "the first is still running");
            fake.answer(Ok(1));
            assert_eq!(fake.fetches.get(), 2);
        });
    }

    #[test]
    fn one_fetch_runs_at_a_time_and_an_event_during_it_fetches_once_more() {
        on_main_context(|| {
            let fake = ready();
            refreshed(&fake);
            refreshed(&fake);
            refreshed(&fake);
            assert_eq!(fake.fetches.get(), 2);
            fake.answer(Ok(2));
            assert_eq!(fake.fetches.get(), 3, "once more, not once per event");
            fake.answer(Ok(3));
            assert_eq!((fake.fetches.get(), fake.set.borrow().clone()), (3, vec![1, 2, 3]));
        });
    }

    #[test]
    fn an_in_place_event_during_a_fetch_publishes_and_fetches_again() {
        on_main_context(|| {
            let fake = ready();
            refreshed(&fake);
            let published = fake.published.get();
            events_applied(&fake, true, false);
            assert_eq!(fake.published.get(), published + 1);
            fake.answer(Ok(2));
            assert_eq!(fake.fetches.get(), 3);
        });
    }

    #[test]
    fn an_in_place_event_with_no_fetch_running_only_publishes() {
        on_main_context(|| {
            let fake = ready();
            events_applied(&fake, true, false);
            assert_eq!((fake.fetches.get(), fake.published.get()), (1, 2));
        });
    }

    #[test]
    fn a_failure_with_no_event_since_isnt_retried() {
        on_main_context(|| {
            let fake = ready();
            refreshed(&fake);
            fake.answer(Err("no".into()));
            assert_eq!(fake.fetches.get(), 2);
            // Idle again: the next event fetches.
            refreshed(&fake);
            assert_eq!(fake.fetches.get(), 3);
        });
    }

    #[test]
    fn dropping_the_source_during_a_fetch_frees_it() {
        on_main_context(|| {
            let fake = ready();
            refreshed(&fake);
            let weak = Rc::downgrade(&fake);
            let waiting = fake.waiting.take();
            drop(fake);
            assert!(weak.upgrade().is_none());
            for answer in waiting {
                let _ = answer.send(Ok(9));
            }
            spin(10);
        });
    }
}
