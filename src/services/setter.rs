// Coalesced writes for writable fields (services.md, "Conventions"): one write per key in flight,
// only the newest value waiting behind it, and a value equal to the current or wanted one never
// sent. Dragging a slider therefore never builds a queue at the daemon.
use std::cell::RefCell;
use std::collections::HashMap;
use std::hash::Hash;
use std::rc::{Rc, Weak};

use super::list::same;
use crate::engine::Value;

/// Called by the sender once the daemon has answered, either way.
pub type Done = Box<dyn FnOnce()>;

type Send<K> = Box<dyn Fn(&K, &Value, Done)>;

struct Slot {
    in_flight: Value,
    waiting: Option<Value>,
}

pub struct Setter<K> {
    send: Send<K>,
    slots: RefCell<HashMap<K, Slot>>,
    weak: Weak<Setter<K>>,
}

impl<K: Eq + Hash + Clone + 'static> Setter<K> {
    /// `send(key, value, done)` sends one write and calls `done` when it's answered.
    pub fn new(send: impl Fn(&K, &Value, Done) + 'static) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            send: Box::new(send),
            slots: RefCell::default(),
            weak: weak.clone(),
        })
    }

    /// Writes `value` to `key`, whose confirmed value is `current`.
    pub fn write(&self, key: K, value: Value, current: &Value) {
        {
            let mut slots = self.slots.borrow_mut();
            if let Some(slot) = slots.get_mut(&key) {
                // Back to the value in flight: nothing need follow it.
                slot.waiting = (!same(&slot.in_flight, &value)).then_some(value);
                return;
            }
            if same(current, &value) {
                return;
            }
            slots.insert(key.clone(), Slot { in_flight: value.clone(), waiting: None });
        }
        self.send_now(key, value);
    }

    // Outside the borrow: a sender may answer at once.
    fn send_now(&self, key: K, value: Value) {
        let weak = self.weak.clone();
        let answered = key.clone();
        let done: Done = Box::new(move || {
            if let Some(setter) = weak.upgrade() {
                setter.answered(answered);
            }
        });
        (self.send)(&key, &value, done);
    }

    // Sends the value that waited, if any; otherwise the key is idle again.
    fn answered(&self, key: K) {
        let next = {
            let mut slots = self.slots.borrow_mut();
            let Some(slot) = slots.get_mut(&key) else { return };
            match slot.waiting.take() {
                Some(value) => {
                    slot.in_flight = value.clone();
                    Some(value)
                }
                None => {
                    slots.remove(&key);
                    None
                }
            }
        };
        if let Some(value) = next {
            self.send_now(key, value);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    type Sent = Rc<RefCell<Vec<(i64, Done)>>>;

    fn setter() -> (Rc<Setter<&'static str>>, Sent) {
        let sent: Sent = Rc::default();
        let log = sent.clone();
        let setter = Setter::new(move |_: &&str, value: &Value, done| {
            log.borrow_mut().push((value.as_i64().unwrap_or(-1), done));
        });
        (setter, sent)
    }

    fn answer_first(sent: &Sent) -> i64 {
        let (value, done) = sent.borrow_mut().remove(0);
        done();
        value
    }

    #[test]
    fn writes_behind_one_in_flight_coalesce_to_the_newest() {
        let (setter, sent) = setter();
        let current = Value::from(10i64);
        for v in [20i64, 30, 40, 50] {
            setter.write("volume", v.into(), &current);
        }
        assert_eq!(sent.borrow().len(), 1);
        assert_eq!(answer_first(&sent), 20);
        assert_eq!(answer_first(&sent), 50, "only the newest waited");
        assert!(sent.borrow().is_empty());
    }

    #[test]
    fn equal_values_are_not_sent() {
        let (setter, sent) = setter();
        setter.write("volume", 10i64.into(), &Value::from(10i64));
        assert!(sent.borrow().is_empty(), "equal to the current value");
        setter.write("volume", 20i64.into(), &Value::from(10i64));
        setter.write("volume", 20i64.into(), &Value::from(10i64));
        answer_first(&sent);
        assert!(sent.borrow().is_empty(), "equal to the one in flight");
    }

    #[test]
    fn going_back_to_the_value_in_flight_sends_nothing_more() {
        let (setter, sent) = setter();
        let current = Value::from(10i64);
        for v in [20i64, 30, 20] {
            setter.write("volume", v.into(), &current);
        }
        assert_eq!(answer_first(&sent), 20);
        assert!(sent.borrow().is_empty());
    }

    #[test]
    fn keys_are_independent_and_an_answer_frees_the_key() {
        let (setter, sent) = setter();
        let current = Value::from(0i64);
        setter.write("a", 1i64.into(), &current);
        setter.write("b", 2i64.into(), &current);
        assert_eq!(sent.borrow().len(), 2);
        answer_first(&sent);
        setter.write("a", 3i64.into(), &current);
        assert_eq!(sent.borrow().len(), 2, "a was idle again, so 3 went out at once");
    }
}
