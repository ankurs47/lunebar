// A pending replacement of the stay-awake surface: waits for an output, then pauses. Dropping it
// cancels both, so a stale wait can't act after `stay_awake` went off or the inhibitor is gone.
use std::cell::RefCell;
use std::rc::Rc;
use std::time::Duration;

use gtk::gio;
use gtk::gio::prelude::*;

use crate::platform::guard::{Handlers, Timer};

pub struct Reopen {
    _timer: Rc<Timer>,
    _output: Rc<RefCell<Option<Handlers<gio::ListModel>>>>,
}

impl Reopen {
    /// Runs `then` after `pause` once `monitors` has an output: at once if it has one, else when
    /// one is added.
    pub fn after_output(
        monitors: &gio::ListModel,
        pause: Duration,
        then: impl FnOnce() + 'static,
    ) -> Self {
        let timer = Rc::new(Timer::default());
        let output = Rc::new(RefCell::new(None));
        if monitors.n_items() > 0 {
            timer.once(pause, then);
        } else {
            let then = RefCell::new(Some(then));
            let id = monitors.connect_items_changed({
                // Weak: the slot owns the handler that owns this closure.
                let (timer, output) = (Rc::downgrade(&timer), Rc::downgrade(&output));
                move |monitors, _, _, _| {
                    if monitors.n_items() > 0
                        && let Some(then) = then.take()
                        && let (Some(timer), Some(output)) = (timer.upgrade(), output.upgrade())
                    {
                        output.take();
                        timer.once(pause, then);
                    }
                }
            });
            output.replace(Some(Handlers::new(monitors, vec![id])));
        }
        Self { _timer: timer, _output: output }
    }
}

#[cfg(test)]
mod tests {
    use std::cell::Cell;
    use std::rc::Weak;
    use std::time::Instant;

    use super::*;
    use crate::testing::{on_main_context, run_until};

    const SHORT: Duration = Duration::from_millis(10);

    fn pump_for(span: Duration) {
        let end = Instant::now() + span;
        run_until(|| Instant::now() > end);
    }

    fn outputs() -> gio::ListStore {
        gio::ListStore::new::<gio::ListStore>()
    }

    fn flag() -> (Rc<Cell<bool>>, impl FnOnce() + 'static) {
        let ran = Rc::new(Cell::new(false));
        (ran.clone(), move || ran.set(true))
    }

    #[test]
    fn waits_for_an_output_before_holding_again() {
        on_main_context(|| {
            let monitors = outputs();
            let (ran, then) = flag();
            let _reopen = Reopen::after_output(monitors.upcast_ref(), SHORT, then);
            pump_for(Duration::from_millis(60));
            assert!(!ran.get(), "no output, no new surface");
            monitors.append(&outputs());
            assert!(run_until(|| ran.get()));
        });
    }

    #[test]
    fn pauses_even_with_an_output() {
        on_main_context(|| {
            let monitors = outputs();
            monitors.append(&outputs());
            let (ran, then) = flag();
            let _reopen =
                Reopen::after_output(monitors.upcast_ref(), Duration::from_millis(50), then);
            assert!(!ran.get(), "not before the pause");
            assert!(run_until(|| ran.get()));
        });
    }

    #[test]
    fn runs_once_and_frees_its_callback() {
        on_main_context(|| {
            let monitors = outputs();
            let probe = Rc::new(());
            let held: Weak<()> = Rc::downgrade(&probe);
            let count = Rc::new(Cell::new(0));
            let seen = count.clone();
            let reopen = Reopen::after_output(monitors.upcast_ref(), SHORT, move || {
                let _probe = &probe;
                seen.set(seen.get() + 1);
            });
            monitors.append(&outputs());
            monitors.append(&outputs());
            assert!(run_until(|| count.get() > 0));
            pump_for(Duration::from_millis(60));
            assert_eq!(count.get(), 1);
            assert_eq!(held.strong_count(), 0, "the handler and the callback are gone");
            drop(reopen);
        });
    }

    #[test]
    fn dropping_while_waiting_disconnects_and_never_runs() {
        on_main_context(|| {
            let monitors = outputs();
            let probe = Rc::new(());
            let held = Rc::downgrade(&probe);
            let (ran, then) = flag();
            let reopen = Reopen::after_output(monitors.upcast_ref(), SHORT, move || {
                let _probe = &probe;
                then();
            });
            drop(reopen);
            assert_eq!(held.strong_count(), 0, "the handler is gone");
            monitors.append(&outputs());
            pump_for(Duration::from_millis(60));
            assert!(!ran.get());
        });
    }

    #[test]
    fn dropping_during_the_pause_cancels_it() {
        on_main_context(|| {
            let monitors = outputs();
            monitors.append(&outputs());
            let (ran, then) = flag();
            let reopen = Reopen::after_output(monitors.upcast_ref(), SHORT, then);
            drop(reopen);
            pump_for(Duration::from_millis(60));
            assert!(!ran.get());
        });
    }
}
