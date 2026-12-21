// Keeps the lists up to date from the event stream: in-place events publish at once, the rest
// fetch a new snapshot (refetch.rs).
use std::cell::RefCell;
use std::rc::{Rc, Weak};

use futures_util::future::{LocalBoxFuture, try_join_all};
use gtk::gio;

use super::ask;
use super::events;
use super::messages::{QUERIES, Snapshot};
use super::state::State;
use crate::platform::io::streams::{Ended, Stream};
use crate::services::compositor::items::{Items, Lists};
use crate::services::compositor::refetch::{self, Refetch, Refetcher};

pub struct Live {
    requests: String,
    items: Weak<Items>,
    state: RefCell<State>,
    refetcher: Refetcher,
}

impl Live {
    pub fn new(requests: String, items: Weak<Items>) -> Rc<Self> {
        Rc::new(Self {
            requests,
            items,
            state: RefCell::default(),
            refetcher: Refetcher::default(),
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

    fn apply(self: &Rc<Self>, lines: &str) {
        let (mut changed, mut stale) = (false, false);
        for event in lines.split('\n').filter_map(events::parse) {
            let in_place = self.state.borrow_mut().apply(event);
            changed |= in_place;
            stale |= !in_place;
        }
        refetch::events_applied(self, changed, stale);
    }
}

impl Refetch for Live {
    const BACKEND: &'static str = "hyprland";
    type Snapshot = Snapshot;

    fn refetcher(&self) -> &Refetcher {
        &self.refetcher
    }

    fn fetch(&self) -> LocalBoxFuture<'static, Result<Snapshot, String>> {
        let path = self.requests.clone();
        Box::pin(async move {
            let replies = try_join_all(QUERIES.map(|query| ask(&path, query))).await?;
            Snapshot::parse(&replies)
        })
    }

    fn set(&self, snapshot: Snapshot) {
        self.state.borrow_mut().set(snapshot);
    }

    fn publish(&self) {
        let Some(items) = self.items.upgrade() else { return };
        let state = self.state.borrow();
        items.publish(Lists {
            workspaces: state.workspaces(),
            windows: state.windows(),
            keyboard_layouts: state.keyboard_layouts(),
            mode: state.submap(),
            ..Lists::default()
        });
    }
}
