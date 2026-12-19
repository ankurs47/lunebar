// Coalesced writes for writable fields (services.md, "Conventions"): one write per key in flight,
// only the newest value waiting behind it, and a value equal to the current or wanted one never
// sent. Dragging a slider therefore never builds a queue at the daemon.
use std::cell::RefCell;
use std::collections::HashMap;
use std::hash::Hash;
use std::rc::{Rc, Weak};

use futures_channel::oneshot;
use futures_util::FutureExt;
use futures_util::future::LocalBoxFuture;

use super::list::same;
use crate::engine::Value;

/// One write on its way: it ends once the daemon has answered, `Err` saying why it refused. The
/// setter logs the refusal, under the service's name.
pub type Sent = LocalBoxFuture<'static, Result<(), String>>;

type Send<K> = Box<dyn Fn(&K, &Value) -> Sent>;

/// A write already answered, for a sender with nothing to send.
pub fn nothing_sent() -> Sent {
    std::future::ready(Ok(())).boxed_local()
}

/// A write a backend answers by calling the `done` it is given, as a `Sent`. Only until #371
/// moves those backends to futures; then each returns its own `Sent`.
pub fn sent_when_done(start: impl FnOnce(Box<dyn FnOnce(bool)>)) -> Sent {
    let (done, answered) = oneshot::channel();
    start(Box::new(move |ok| {
        let _ = done.send(ok);
    }));
    async move {
        match answered.await {
            Ok(true) => Ok(()),
            Ok(false) => Err("the daemon refused it".to_owned()),
            // Dropped unanswered (stopped or swapped out): nothing to report.
            Err(_) => Ok(()),
        }
    }
    .boxed_local()
}

struct Slot {
    in_flight: Value,
    waiting: Option<Value>,
}

pub struct Setter<K> {
    /// The service's name, for the log.
    target: &'static str,
    send: Send<K>,
    slots: RefCell<HashMap<K, Slot>>,
    weak: Weak<Setter<K>>,
}

impl<K: Eq + Hash + Clone + std::fmt::Debug + 'static> Setter<K> {
    /// `send(key, value)` sends one write, the future it returns ending when it's answered. A
    /// write goes through once sent, even if the setter is dropped meanwhile.
    pub fn new(target: &'static str, send: impl Fn(&K, &Value) -> Sent + 'static) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            target,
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

    // Outside the borrow: a sender may build its future from the setter's own state.
    fn send_now(&self, key: K, value: Value) {
        let sent = (self.send)(&key, &value);
        let (weak, target) = (self.weak.clone(), self.target);
        gtk::glib::spawn_future_local(async move {
            if let Err(e) = sent.await {
                log::warn!(target: target, "writing {key:?} failed: {e}");
            }
            if let Some(setter) = weak.upgrade() {
                setter.answered(key);
            }
        });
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
    use crate::testing::{on_main_context, run_until};

    type Answer = oneshot::Sender<Result<(), String>>;
    type Sends = Rc<RefCell<Vec<(i64, oneshot::Sender<()>)>>>;

    fn setter() -> (Rc<Setter<&'static str>>, Sends) {
        let sent: Sends = Rc::default();
        let log = sent.clone();
        let setter = Setter::new("test", move |_: &&str, value: &Value| {
            let (answer, answered) = oneshot::channel();
            log.borrow_mut().push((value.as_i64().unwrap_or(-1), answer));
            async move {
                let _ = answered.await;
                Ok(())
            }
            .boxed_local()
        });
        (setter, sent)
    }

    // Answers the oldest write, and lets the setter hear of it.
    fn answer_first(sent: &Sends) -> i64 {
        let (value, answer) = sent.borrow_mut().remove(0);
        let _ = answer.send(());
        value
    }

    fn next_write(sent: &Sends, writes: usize) {
        assert!(run_until(|| sent.borrow().len() >= writes), "the next write went out");
    }

    #[test]
    fn writes_behind_one_in_flight_coalesce_to_the_newest() {
        on_main_context(|| {
            let (setter, sent) = setter();
            let current = Value::from(10i64);
            for v in [20i64, 30, 40, 50] {
                setter.write("volume", v.into(), &current);
            }
            assert_eq!(sent.borrow().len(), 1);
            assert_eq!(answer_first(&sent), 20);
            next_write(&sent, 1);
            assert_eq!(answer_first(&sent), 50, "only the newest waited");
            assert!(sent.borrow().is_empty());
        });
    }

    #[test]
    fn equal_values_are_not_sent() {
        on_main_context(|| {
            let (setter, sent) = setter();
            setter.write("volume", 10i64.into(), &Value::from(10i64));
            assert!(sent.borrow().is_empty(), "equal to the current value");
            setter.write("volume", 20i64.into(), &Value::from(10i64));
            setter.write("volume", 20i64.into(), &Value::from(10i64));
            answer_first(&sent);
            crate::testing::turn();
            assert!(sent.borrow().is_empty(), "equal to the one in flight");
        });
    }

    #[test]
    fn going_back_to_the_value_in_flight_sends_nothing_more() {
        on_main_context(|| {
            let (setter, sent) = setter();
            let current = Value::from(10i64);
            for v in [20i64, 30, 20] {
                setter.write("volume", v.into(), &current);
            }
            assert_eq!(answer_first(&sent), 20);
            crate::testing::turn();
            assert!(sent.borrow().is_empty());
        });
    }

    #[test]
    fn keys_are_independent_and_an_answer_frees_the_key() {
        on_main_context(|| {
            let (setter, sent) = setter();
            let current = Value::from(0i64);
            setter.write("a", 1i64.into(), &current);
            setter.write("b", 2i64.into(), &current);
            assert_eq!(sent.borrow().len(), 2);
            answer_first(&sent);
            // Until the setter hears of it, "a" is still in flight.
            crate::testing::turn();
            setter.write("a", 3i64.into(), &current);
            assert_eq!(sent.borrow().len(), 2, "a was idle again, so 3 went out at once");
        });
    }

    #[test]
    fn a_write_sent_goes_through_though_the_setter_is_dropped() {
        on_main_context(|| {
            let (setter, sent) = setter();
            setter.write("volume", 20i64.into(), &Value::from(10i64));
            let weak = Rc::downgrade(&setter);
            drop(setter);
            assert!(weak.upgrade().is_none(), "the setter is freed");
            crate::testing::turn();
            let (_, answer) = sent.borrow_mut().remove(0);
            assert!(!answer.is_canceled(), "the write is still waited for");
            assert!(answer.send(()).is_ok());
        });
    }

    #[test]
    fn a_refused_write_frees_its_key_and_sends_the_one_behind_it() {
        on_main_context(|| {
            let sent: Rc<RefCell<Vec<Answer>>> = Rc::default();
            let log = sent.clone();
            let setter = Setter::new("test", move |_: &&str, _: &Value| {
                let (answer, answered) = oneshot::channel();
                log.borrow_mut().push(answer);
                async move { answered.await.unwrap_or(Ok(())) }.boxed_local()
            });
            let current = Value::from(0i64);
            setter.write("volume", 1i64.into(), &current);
            setter.write("volume", 2i64.into(), &current);
            let refuse = sent.borrow_mut().remove(0);
            assert!(refuse.send(Err("no".into())).is_ok());
            assert!(run_until(|| sent.borrow().len() == 1), "the waiting value went out");
            let answer = sent.borrow_mut().remove(0);
            assert!(answer.send(Ok(())).is_ok());
            crate::testing::turn();
            setter.write("volume", 3i64.into(), &current);
            assert_eq!(sent.borrow().len(), 1, "the key was idle again, so 3 went out at once");
        });
    }

    #[test]
    fn a_callback_dropped_unanswered_is_not_a_failure() {
        on_main_context(|| {
            let sent = sent_when_done(drop);
            let result = Rc::new(RefCell::new(None));
            let slot = result.clone();
            gtk::glib::spawn_future_local(async move {
                *slot.borrow_mut() = Some(sent.await);
            });
            assert!(run_until(|| result.borrow().is_some()));
            assert_eq!(result.take(), Some(Ok(())));
        });
    }

    #[test]
    fn a_callback_that_says_no_is_a_refusal() {
        on_main_context(|| {
            let sent = sent_when_done(|done| done(false));
            let result = Rc::new(RefCell::new(None));
            let slot = result.clone();
            gtk::glib::spawn_future_local(async move {
                *slot.borrow_mut() = Some(sent.await);
            });
            assert!(run_until(|| result.borrow().is_some()));
            assert_eq!(result.take(), Some(Err("the daemon refused it".to_owned())));
        });
    }

    #[test]
    fn a_write_a_backend_answers_by_callback_ends_when_it_calls_back() {
        on_main_context(|| {
            let slot = Rc::new(RefCell::new(None));
            let held = slot.clone();
            let sent = sent_when_done(move |done| *held.borrow_mut() = Some(done));
            let ended = Rc::new(std::cell::Cell::new(false));
            let flag = ended.clone();
            gtk::glib::spawn_future_local(async move {
                let _ = sent.await;
                flag.set(true);
            });
            assert!(!ended.get());
            (slot.take().expect("asked"))(true);
            assert!(run_until(|| ended.get()));
        });
    }
}
