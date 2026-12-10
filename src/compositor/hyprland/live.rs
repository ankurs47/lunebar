// Keeps the lists up to date from the event stream: in-place events publish at once, the rest
// fetch a new snapshot. One fetch runs at a time; events during it fetch once more after it, so
// the last snapshot is never older than the last event.
use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};

use futures_util::future::try_join_all;
use gtk::{gio, glib};

use super::ask;
use super::events;
use super::messages::{QUERIES, Snapshot};
use super::state::State;
use crate::compositor::items::Items;
use crate::host::streams::{Ended, Stream};

pub struct Live {
    requests: String,
    items: Weak<Items>,
    state: RefCell<State>,
    fetching: Cell<bool>,
    stale: Cell<bool>,
}

impl Live {
    pub fn new(requests: String, items: Weak<Items>) -> Rc<Self> {
        Rc::new(Self {
            requests,
            items,
            state: RefCell::default(),
            // Until the first snapshot: events before it only make it stale.
            fetching: Cell::new(true),
            stale: Cell::new(false),
        })
    }

    /// Opens the event stream at `path`, applying each batch of events.
    pub async fn listen(self: &Rc<Self>, path: &str) -> Result<Stream, String> {
        let weak = Rc::downgrade(self);
        let on_lines = move |lines: String| {
            if let Some(live) = weak.upgrade() {
                live.apply(&lines);
            }
        };
        let on_end = |ended: Ended| {
            let reason = ended.error.unwrap_or_else(|| "hyprland closed it".to_owned());
            log::warn!(target: "compositor", "hyprland event stream ended: {reason}");
        };
        Stream::connect(path, &gio::Cancellable::new(), on_lines, on_end)
            .await
            .map_err(|e| format!("can't connect to {path}: {e}"))
    }

    /// Fetches and publishes the first snapshot, then whatever events made stale meanwhile.
    pub async fn first_snapshot(self: &Rc<Self>) -> Result<(), String> {
        let snapshot = fetch(&self.requests).await;
        self.fetching.set(false);
        self.state.borrow_mut().set(snapshot?);
        self.publish();
        if self.stale.take() {
            self.refresh();
        }
        Ok(())
    }

    fn apply(self: &Rc<Self>, lines: &str) {
        let (mut changed, mut stale) = (false, false);
        for event in lines.split('\n').filter_map(events::parse) {
            let in_place = self.state.borrow_mut().apply(event);
            changed |= in_place;
            stale |= !in_place;
        }
        if changed && self.state.borrow().ready() {
            self.publish();
        }
        if stale {
            self.refresh();
        }
    }

    // Fetches a snapshot, or another after the one running.
    pub fn refresh(self: &Rc<Self>) {
        if self.fetching.replace(true) {
            return self.stale.set(true);
        }
        glib::spawn_future_local(refetch(Rc::downgrade(self)));
    }

    fn publish(&self) {
        let Some(items) = self.items.upgrade() else { return };
        let state = self.state.borrow();
        items.set_workspaces(state.workspaces());
        items.set_windows(state.windows());
        items.set_keyboard_layouts(state.keyboard_layouts());
        items.set_mode(state.submap());
        items.changed();
    }
}

// Fetches until no event came during the last fetch, failed or not. A failure with no event since
// waits for the next one, so a Hyprland that keeps failing isn't asked in a loop.
async fn refetch(live: Weak<Live>) {
    loop {
        let Some(path) = live.upgrade().map(|l| {
            l.stale.set(false);
            l.requests.clone()
        }) else {
            return;
        };
        let snapshot = fetch(&path).await;
        let Some(live) = live.upgrade() else { return };
        match snapshot {
            Ok(snapshot) => {
                live.state.borrow_mut().set(snapshot);
                live.publish();
            }
            Err(e) => log::warn!(target: "compositor", "hyprland: {e}"),
        }
        if !live.stale.get() {
            return live.fetching.set(false);
        }
    }
}

async fn fetch(path: &str) -> Result<Snapshot, String> {
    let replies = try_join_all(QUERIES.map(|query| ask(path, query))).await?;
    Snapshot::parse(&replies)
}
