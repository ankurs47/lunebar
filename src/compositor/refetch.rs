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
