// What a service last published, and the runtimes subscribed to its changes (architecture.md,
// "Service base"): one per service and process, so a runtime opened after a reload starts from
// the same values. Each snapshot's changes are pushed to every subscriber as one update.
use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};

use super::list;
use super::table::{Kind, Table};
use crate::value::Value;

type Subscriber = Rc<dyn Fn(Value)>;

pub struct Published {
    table: &'static Table,
    /// One value per field, in the table's order.
    current: RefCell<Vec<Value>>,
    subscribers: RefCell<Vec<(u64, Subscriber)>>,
    next_id: Cell<u64>,
    /// Whether a snapshot was published: until then the values are neutral, and JS holds the
    /// fields pending (api.md, "Pending").
    ready: Cell<bool>,
    /// Whether `refresh` replaced values before the first snapshot. A runtime may have read any
    /// of them in between, so that snapshot sends every field instead of what changed.
    refreshed: Cell<bool>,
}

impl Published {
    /// `values` has one value per field of `table`, in order: neutral ones, until the first
    /// `publish`.
    pub fn new(table: &'static Table, values: Vec<Value>) -> Rc<Self> {
        check_len(table, &values);
        Rc::new(Self {
            table,
            current: RefCell::new(values),
            subscribers: RefCell::default(),
            next_id: Cell::new(0),
            ready: Cell::new(false),
            refreshed: Cell::new(false),
        })
    }

    /// As `new`, with `values` already a snapshot.
    pub fn ready(table: &'static Table, values: Vec<Value>) -> Rc<Self> {
        let published = Self::new(table, values);
        published.ready.set(true);
        published
    }

    pub fn table(&self) -> &'static Table {
        self.table
    }

    pub fn is_ready(&self) -> bool {
        self.ready.get()
    }

    /// Every field's current value, by name.
    pub fn values(&self) -> Value {
        let current = self.current.borrow();
        Value::object(
            self.table.fields.iter().zip(current.iter()).map(|(f, v)| (f.name, v.clone())),
        )
    }

    /// Takes `values` as current and sends each subscriber what changed. The first is always
    /// sent, empty if nothing changed, since it ends the fields' pending.
    pub fn publish(&self, values: Vec<Value>) {
        check_len(self.table, &values);
        let first = !self.ready.replace(true);
        let old = self.current.replace(values);
        let all = first && self.refreshed.take();
        let changed = update(self.table, &old, &self.current.borrow(), all);
        let Some(update) = changed.or_else(|| first.then(empty_update)) else { return };
        // Called outside the borrow: a subscriber's runtime may unsubscribe while it handles one.
        let subscribers: Vec<Subscriber> =
            self.subscribers.borrow().iter().map(|(_, s)| s.clone()).collect();
        for subscriber in subscribers {
            subscriber(update.clone());
        }
    }

    /// As `publish`, except that before the first snapshot it only replaces the neutral values, so
    /// the fields stay pending: for what an option changes before the backend has answered.
    pub fn refresh(&self, values: Vec<Value>) {
        check_len(self.table, &values);
        if self.ready.get() {
            self.publish(values);
        } else {
            self.current.replace(values);
            self.refreshed.set(true);
        }
    }

    /// Calls `f(update)` with each snapshot's changes until the subscription is dropped.
    pub fn subscribe(self: &Rc<Self>, f: impl Fn(Value) + 'static) -> Subscription {
        let id = self.next_id.get() + 1;
        self.next_id.set(id);
        self.subscribers.borrow_mut().push((id, Rc::new(f)));
        Subscription { published: Rc::downgrade(self), id }
    }

    pub fn subscriber_count(&self) -> usize {
        self.subscribers.borrow().len()
    }
}

/// A runtime's subscription; dropping it (freeing its handle) unsubscribes.
pub struct Subscription {
    published: Weak<Published>,
    id: u64,
}

impl Drop for Subscription {
    fn drop(&mut self) {
        if let Some(p) = self.published.upgrade() {
            p.subscribers.borrow_mut().retain(|(id, _)| *id != self.id);
        }
    }
}

/// One delivery that turns `old` into `new`, so JS applies a snapshot at once: `{ lists, values }`,
/// `lists` a change per changed list (`{ field, add, update, remove, order }`), `values` the
/// changed plain and item fields by name. JS applies the lists first, so an item field naming an
/// item added in the same snapshot finds it. `None` when nothing changed; with `all`, every plain
/// and item field counts as changed.
fn update(table: &Table, old: &[Value], new: &[Value], all: bool) -> Option<Value> {
    let mut values = Vec::new();
    let mut lists = Vec::new();
    for ((field, before), after) in table.fields.iter().zip(old).zip(new) {
        match (field.kind, before, after) {
            (Kind::Constant, ..) => {}
            (Kind::List, Value::Array(before), Value::Array(after)) => {
                if let Some(Value::Object(mut change)) = list::diff(before, after) {
                    change.insert(0, ("field".to_owned(), field.name.into()));
                    lists.push(Value::Object(change));
                }
            }
            _ if all || !list::same(before, after) => values.push((field.name, after.clone())),
            _ => {}
        }
    }
    if lists.is_empty() && values.is_empty() {
        return None;
    }
    Some(Value::object([("lists", Value::Array(lists)), ("values", Value::object(values))]))
}

// A service's values function and its table list the same fields; a short one would silently
// drop the rest in the diff.
fn check_len(table: &Table, values: &[Value]) {
    debug_assert_eq!(
        values.len(),
        table.fields.len(),
        "{}: values don't match its table",
        table.name
    );
}

fn empty_update() -> Value {
    Value::object([("lists", Value::Array(Vec::new())), ("values", Value::Object(Vec::new()))])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::services::core::table::Field;

    static TABLE: Table = Table {
        name: "test",
        fields: &[
            Field::new("name", Kind::Constant),
            Field::new("level", Kind::Value),
            Field::new("items", Kind::List),
            Field::new("current", Kind::Item("items")),
        ],
        ..Table::NONE
    };

    fn values(name: &str, level: i64, items: &[&str], current: Value) -> Vec<Value> {
        let items = items.iter().map(|&id| Value::object([("id", id.into())])).collect();
        vec![name.into(), level.into(), Value::Array(items), current]
    }

    fn recorded(published: &Rc<Published>) -> (Subscription, Rc<RefCell<Vec<Value>>>) {
        let log = Rc::new(RefCell::new(Vec::new()));
        let sink = log.clone();
        let subscription = published.subscribe(move |update| sink.borrow_mut().push(update));
        (subscription, log)
    }

    #[test]
    fn a_snapshot_is_one_update_with_only_what_changed() {
        let published = Published::ready(&TABLE, values("a", 1, &["1"], Value::Null));
        let (_subscription, log) = recorded(&published);
        published.publish(values("b", 1, &["1"], Value::Null));
        assert!(log.borrow().is_empty(), "constants and equal values send nothing");
        published.publish(values("b", 2, &["1", "2"], "2".into()));
        let log = log.borrow();
        assert_eq!(log.len(), 1);
        let Value::Array(lists) = log[0].get("lists") else { panic!("lists: {log:?}") };
        assert_eq!(lists.len(), 1);
        assert_eq!(*lists[0].get("field"), Value::from("items"));
        let values = log[0].get("values");
        assert_eq!(*values.get("level"), Value::from(2i64));
        assert_eq!(*values.get("current"), Value::from("2"));
        assert_eq!(*values.get("name"), Value::Null, "constants never change");
    }

    #[test]
    fn the_first_snapshot_is_sent_even_when_nothing_changed() {
        let published = Published::new(&TABLE, values("a", 1, &[], Value::Null));
        let (_subscription, log) = recorded(&published);
        assert!(!published.is_ready());
        published.publish(values("a", 1, &[], Value::Null));
        published.publish(values("a", 1, &[], Value::Null));
        assert!(published.is_ready());
        let log = log.borrow();
        assert_eq!(log.len(), 1, "only the first");
        assert_eq!(*log[0].get("lists"), Value::Array(Vec::new()));
        assert_eq!(*log[0].get("values"), Value::Object(Vec::new()));
    }

    #[test]
    fn the_first_snapshot_sends_what_a_refresh_changed_for_early_readers() {
        let published = Published::new(&TABLE, values("a", 1, &[], Value::Null));
        let (_subscription, log) = recorded(&published);
        published.refresh(values("a", 5, &[], Value::Null));
        assert!(!published.is_ready());
        assert!(log.borrow().is_empty(), "a refresh sends nothing");
        published.publish(values("a", 5, &[], Value::Null));
        let log = log.borrow();
        assert_eq!(log.len(), 1);
        assert_eq!(*log[0].get("values").get("level"), Value::from(5i64));
    }

    #[test]
    fn a_refresh_back_to_the_neutral_value_is_still_sent_to_early_readers() {
        let published = Published::new(&TABLE, values("a", 1, &[], Value::Null));
        let (_subscription, log) = recorded(&published);
        published.refresh(values("a", 5, &[], Value::Null));
        published.refresh(values("a", 1, &[], Value::Null));
        published.publish(values("a", 1, &[], Value::Null));
        assert_eq!(*log.borrow()[0].get("values").get("level"), Value::from(1i64));
    }

    #[test]
    fn dropping_the_subscription_unsubscribes() {
        let published = Published::ready(&TABLE, values("a", 1, &[], Value::Null));
        let (subscription, log) = recorded(&published);
        assert_eq!(published.subscriber_count(), 1);
        drop(subscription);
        assert_eq!(published.subscriber_count(), 0);
        published.publish(values("a", 2, &[], Value::Null));
        assert!(log.borrow().is_empty());
    }

    #[test]
    fn values_are_by_field_name() {
        let published = Published::new(&TABLE, values("a", 1, &[], Value::Null));
        assert_eq!(*published.values().get("level"), Value::from(1i64));
        assert_eq!(*published.values().get("name"), Value::from("a"));
    }
}
