// Keeps the lists up to date from Sway's events: mode and title changes apply in place, the rest
// fetch a new snapshot (refetch.rs).
use std::cell::RefCell;
use std::rc::{Rc, Weak};

use futures_util::future::LocalBoxFuture;
use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::ipc::{Connection, Message, SUBSCRIBE, ask};
use super::messages::{EVENTS, QUERIES, Snapshot, event};
use super::state::State;
use crate::services::compositor::items::{Items, Lists};
use crate::services::compositor::refetch::{self, Refetch, Refetcher};

pub struct Live {
    socket: String,
    items: Weak<Items>,
    pub state: RefCell<State>,
    refetcher: Refetcher,
}

/// The event connection; dropping it closes it.
pub struct Subscription(gio::Cancellable);

impl Drop for Subscription {
    fn drop(&mut self) {
        self.0.cancel();
    }
}

impl Live {
    pub fn new(socket: String, items: Weak<Items>) -> Rc<Self> {
        Rc::new(Self { socket, items, state: RefCell::default(), refetcher: Refetcher::default() })
    }

    /// Subscribes to the events, applying each batch of them from then on.
    pub async fn listen(self: &Rc<Self>) -> Result<Subscription, String> {
        let mut connection = Connection::open(&self.socket).await?;
        connection.send(SUBSCRIBE, EVENTS).await?;
        let mut messages = connection.read().await?;
        subscribed(&messages[0])?;
        messages.remove(0);
        self.apply(&messages);
        let cancel = gio::Cancellable::new();
        let reading =
            gio::CancellableFuture::new(read(connection, Rc::downgrade(self)), cancel.clone());
        glib::spawn_future_local(async move {
            if let Ok(e) = reading.await {
                log::warn!(target: "compositor", "sway event stream ended: {e}");
            }
        });
        Ok(Subscription(cancel))
    }

    fn apply(self: &Rc<Self>, messages: &[Message]) {
        let (mut changed, mut stale) = (false, false);
        for event in messages.iter().filter_map(event) {
            let in_place = self.state.borrow_mut().apply(event);
            changed |= in_place;
            stale |= !in_place;
        }
        refetch::events_applied(self, changed, stale);
    }
}

impl Refetch for Live {
    const BACKEND: &'static str = "sway";
    type Snapshot = Snapshot;

    fn refetcher(&self) -> &Refetcher {
        &self.refetcher
    }

    fn fetch(&self) -> LocalBoxFuture<'static, Result<Snapshot, String>> {
        let socket = self.socket.clone();
        Box::pin(
            async move { Snapshot::parse(&ask(&socket, &QUERIES.map(|query| (query, ""))).await?) },
        )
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
            mode: state.mode(),
            ..Lists::default()
        });
    }
}

fn subscribed(reply: &Message) -> Result<(), String> {
    let success = serde_json::from_str::<serde_json::Value>(&reply.payload)
        .ok()
        .and_then(|v| v["success"].as_bool());
    match (reply.kind, success) {
        (SUBSCRIBE, Some(true)) => Ok(()),
        _ => Err(format!("sway refused the subscription: {}", reply.payload)),
    }
}

// Reads events until the connection ends; why it ended.
async fn read(mut connection: Connection, live: Weak<Live>) -> String {
    loop {
        let messages = match connection.read().await {
            Ok(messages) => messages,
            Err(e) => return e,
        };
        let Some(live) = live.upgrade() else { return "the backend stopped".to_owned() };
        live.apply(&messages);
    }
}
