// Keeps the lists up to date from Sway's events: mode and title changes apply in place, the rest
// fetch a new snapshot. One fetch runs at a time; events during it fetch once more after it, so
// the last snapshot is never older than the last event.
use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};

use futures_util::future::try_join_all;
use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::ipc::{Connection, Message, SUBSCRIBE, ask};
use super::messages::{EVENTS, QUERIES, Snapshot, event};
use super::state::State;
use crate::compositor::items::Items;

pub struct Live {
    socket: String,
    items: Weak<Items>,
    pub state: RefCell<State>,
    fetching: Cell<bool>,
    stale: Cell<bool>,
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
        Rc::new(Self {
            socket,
            items,
            state: RefCell::default(),
            // Until the first snapshot: events before it only make it stale.
            fetching: Cell::new(true),
            stale: Cell::new(false),
        })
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

    /// Fetches and publishes the first snapshot, then whatever events made stale meanwhile.
    pub async fn first_snapshot(self: &Rc<Self>) -> Result<(), String> {
        let snapshot = fetch(&self.socket).await;
        self.fetching.set(false);
        self.state.borrow_mut().set(snapshot?);
        self.publish();
        if self.stale.take() {
            self.refresh();
        }
        Ok(())
    }

    fn apply(self: &Rc<Self>, messages: &[Message]) {
        let (mut changed, mut stale) = (false, false);
        for event in messages.iter().filter_map(event) {
            let in_place = self.state.borrow_mut().apply(event);
            changed |= in_place;
            stale |= !in_place;
        }
        if changed {
            self.publish();
        }
        if stale {
            self.refresh();
        }
    }

    // Fetches a snapshot, or another after the one running.
    fn refresh(self: &Rc<Self>) {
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
        items.set_mode(state.mode());
        items.changed();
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

// Fetches until no event came during the last fetch, failed or not. A failure with no event since
// waits for the next one, so a Sway that keeps failing isn't asked in a loop.
async fn refetch(live: Weak<Live>) {
    loop {
        let Some(socket) = live.upgrade().map(|l| {
            l.stale.set(false);
            l.socket.clone()
        }) else {
            return;
        };
        let snapshot = fetch(&socket).await;
        let Some(live) = live.upgrade() else { return };
        match snapshot {
            Ok(snapshot) => {
                live.state.borrow_mut().set(snapshot);
                live.publish();
            }
            Err(e) => log::warn!(target: "compositor", "sway: {e}"),
        }
        if !live.stale.get() {
            return live.fetching.set(false);
        }
    }
}

async fn fetch(socket: &str) -> Result<Snapshot, String> {
    let replies = try_join_all(QUERIES.map(|query| ask(socket, query, ""))).await?;
    Snapshot::parse(&replies)
}
