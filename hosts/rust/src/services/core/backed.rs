// The core of a service with a backend: follows its feeds on the backend, and republishes the
// backend's snapshot after each change. Swapping the backend stops the old one.
use std::cell::RefCell;
use std::rc::Rc;

use super::error::action_failed;
use super::feeds::Feeds;
use super::published::Published;
use super::source::Source;
use super::table::Table;
use crate::services::AsyncResult;
use crate::value::Value;

type Values<S> = Box<dyn Fn(&S) -> Vec<Value>>;

pub struct Backed<B: ?Sized + Source> {
    backend: RefCell<Rc<B>>,
    published: Rc<Published>,
    feeds: Rc<Feeds>,
    follow_of: fn(&Feeds) -> B::Follow,
    values: Values<B::Snapshot>,
    /// Called after each republish and each follow: media's position ticker.
    after: RefCell<Option<Rc<dyn Fn()>>>,
}

impl<B: ?Sized + Source + 'static> Backed<B> {
    /// `follow_of(feeds)` is what to follow while those feeds run; `values(snapshot)` the table's
    /// values, in order.
    pub fn new(
        table: &'static Table,
        backend: Rc<B>,
        follow_of: fn(&Feeds) -> B::Follow,
        values: impl Fn(&B::Snapshot) -> Vec<Value> + 'static,
    ) -> Rc<Self> {
        let backed = Rc::new(Self {
            published: Published::new(table, values(&B::Snapshot::default())),
            feeds: Feeds::new(table.feeds()),
            backend: RefCell::new(backend.clone()),
            follow_of,
            values: Box::new(values),
            after: RefCell::default(),
        });
        let weak = Rc::downgrade(&backed);
        backed.feeds.listen(move |_, _| {
            if let Some(b) = weak.upgrade() {
                b.follow();
                b.updated();
            }
        });
        // Not published: the fields stay pending until the backend's first change.
        backed.attach(&backend);
        backed
    }

    /// Swaps the backend and publishes its snapshot: tests fake the daemon with it.
    pub fn use_backend(self: &Rc<Self>, backend: Rc<B>) {
        let old = self.backend.replace(backend.clone());
        old.follow(B::Follow::default());
        old.listen(Rc::new(|| {}));
        self.attach(&backend);
        self.republish();
    }

    fn attach(self: &Rc<Self>, backend: &Rc<B>) {
        let weak = Rc::downgrade(self);
        backend.listen(Rc::new(move || {
            if let Some(b) = weak.upgrade() {
                b.republish();
            }
        }));
        self.follow();
    }

    pub fn backend(&self) -> Rc<B> {
        self.backend.borrow().clone()
    }

    pub fn published(&self) -> &Rc<Published> {
        &self.published
    }

    pub fn feeds(&self) -> &Rc<Feeds> {
        &self.feeds
    }

    pub fn republish(&self) {
        self.published.publish((self.values)(&self.backend().snapshot()));
        self.updated();
    }

    /// As `republish`, but the fields stay pending until the backend's first snapshot: for an
    /// option that changes what the table publishes.
    pub fn refresh(&self) {
        self.published.refresh((self.values)(&self.backend().snapshot()));
        self.updated();
    }

    /// An async method's result: `outcome` once it's done, as the service's `action` failing or
    /// `null`. The feed is held for the call's whole life (a pairing or join waits up to a minute),
    /// then lingers as after any reader; a cancelled call drops the lease with the future.
    pub fn run_async<E: std::fmt::Display + 'static>(
        &self,
        action: impl Into<String>,
        feed: &str,
        outcome: impl Future<Output = Result<(), E>> + 'static,
    ) -> AsyncResult {
        let service = self.published.table().name;
        let lease = self.feeds.acquire(feed);
        let action = action.into();
        Box::pin(async move {
            let result = outcome.await;
            drop(lease);
            result.map(|()| Value::Null).map_err(|e| action_failed(service, &action, e))
        })
    }

    /// Calls `f` after each republish and each follow, replacing what was set.
    pub fn after_update(&self, f: impl Fn() + 'static) {
        self.after.replace(Some(Rc::new(f)));
    }

    // Outside the borrow: `f` may republish.
    fn updated(&self) {
        let after = self.after.borrow().clone();
        if let Some(f) = after {
            f();
        }
    }

    fn follow(&self) {
        self.backend().follow((self.follow_of)(&self.feeds));
    }
}

#[cfg(test)]
mod tests {
    use std::rc::Rc;

    use super::*;
    use crate::services::battery::Snapshot;
    use crate::services::battery::fake::Fake;
    use crate::services::core::table::{Field, Kind};

    static TABLE: Table = Table {
        name: "test",
        fields: &[Field::new("on_battery", Kind::Value).feed("battery")],
        ..Table::NONE
    };

    fn backed(fake: &Rc<Fake>) -> Rc<Backed<Fake>> {
        let values = |s: &Snapshot| vec![s.on_battery.into()];
        let backed = Backed::new(&TABLE, fake.clone(), |feeds| feeds.running("battery"), values);
        // Stopping at once: a linger would need the main context.
        backed.feeds().set_linger(std::time::Duration::ZERO);
        backed
    }

    fn on_battery(on: bool) -> Snapshot {
        Snapshot { on_battery: on, ..Snapshot::default() }
    }

    #[test]
    fn a_swap_stops_the_old_backend_and_publishes_the_new() {
        let (old, new) = (Rc::new(Fake::default()), Rc::new(Fake::default()));
        let backed = backed(&old);
        let _lease = backed.feeds().acquire("battery");
        assert!(old.following());
        new.set(on_battery(true));
        backed.use_backend(new.clone());
        assert!(!old.following() && new.following());
        assert_eq!(*backed.published().values().get("on_battery"), Value::from(true));
        old.set(on_battery(false));
        assert_eq!(*backed.published().values().get("on_battery"), Value::from(true));
    }

    #[test]
    fn a_swapped_out_backend_no_longer_republishes() {
        let (old, new) = (Rc::new(Fake::default()), Rc::new(Fake::default()));
        let backed = backed(&old);
        backed.use_backend(new);
        let log = Rc::new(std::cell::Cell::new(0));
        let count = log.clone();
        let _subscription = backed.published().subscribe(move |_| count.set(count.get() + 1));
        old.set(on_battery(true));
        assert_eq!(log.get(), 0, "the old backend's change is ignored");
    }

    #[test]
    fn an_async_call_holds_its_feed_until_it_ends_or_is_dropped() {
        use futures_util::FutureExt;
        let fake = Rc::new(Fake::default());
        let backed = backed(&fake);
        let pending =
            backed.run_async("join", "battery", std::future::pending::<Result<(), String>>());
        assert!(fake.following(), "held while the call waits");
        drop(pending);
        assert!(!fake.following(), "released with a dropped call");
        let done = backed.run_async("join", "battery", std::future::ready(Ok::<(), String>(())));
        assert_eq!(done.now_or_never().expect("done"), Ok(Value::Null));
        assert!(!fake.following());
        let failed = backed.run_async("join", "battery", std::future::ready(Err("no secrets")));
        let error = failed.now_or_never().expect("done").expect_err("failed");
        assert_eq!(error.message, "test: join: no secrets");
        assert_eq!(error.to_value().string("reason").as_deref(), Some("No secrets"));
    }

    #[test]
    fn the_backend_does_not_keep_it_alive() {
        let fake = Rc::new(Fake::default());
        let backed = backed(&fake);
        let weak = Rc::downgrade(&backed);
        drop(backed);
        assert!(weak.upgrade().is_none());
        fake.set(on_battery(true));
    }
}
