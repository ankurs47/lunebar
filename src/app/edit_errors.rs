// The failed-edit notification (diagnostics.md, "Failed-edit notification"): one desktop
// notification while the config or a stylesheet fails to load. It names every failing part, is
// replaced as they change, and is withdrawn once none fails.
use std::cell::RefCell;
use std::collections::BTreeMap;
use std::rc::{Rc, Weak};

use crate::dbus::notifier::Notifier;

const SUMMARY: &str = "Lunebar: an edit didn't load";
/// The most lines of one part's error the notification shows; the log has them all.
const MAX_LINES: usize = 6;

/// What can fail to load on its own.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub(super) enum Part {
    Config,
    Styles,
}

pub(super) struct EditErrors {
    notifier: Rc<dyn Notifier>,
    state: RefCell<State>,
}

struct State {
    /// Each failing part's error.
    failing: BTreeMap<Part, String>,
    /// `notify_errors` of the last config that loaded; on until one has.
    enabled: bool,
    /// The notification shown, 0 for none.
    id: u32,
    /// A `show` waits for its id; changes meanwhile wait for it, so it's replaced, not doubled.
    showing: bool,
    /// What's shown, or being shown, is out of date.
    stale: bool,
}

impl EditErrors {
    pub(super) fn new(notifier: Rc<dyn Notifier>) -> Rc<Self> {
        let state =
            State { failing: BTreeMap::new(), enabled: true, id: 0, showing: false, stale: false };
        Rc::new(Self { notifier, state: RefCell::new(state) })
    }

    pub(super) fn fail(self: &Rc<Self>, part: Part, error: &str) {
        self.state.borrow_mut().failing.insert(part, error.to_owned());
        self.update();
    }

    pub(super) fn clear(self: &Rc<Self>, part: Part) {
        let was_failing = self.state.borrow_mut().failing.remove(&part).is_some();
        if was_failing {
            self.update();
        }
    }

    pub(super) fn set_enabled(self: &Rc<Self>, enabled: bool) {
        let changed = std::mem::replace(&mut self.state.borrow_mut().enabled, enabled) != enabled;
        if changed {
            self.update();
        }
    }

    // Shows what fails in place of what's shown, or withdraws it once nothing does.
    fn update(self: &Rc<Self>) {
        let mut state = self.state.borrow_mut();
        if state.showing {
            state.stale = true;
        } else if state.enabled && !state.failing.is_empty() {
            state.showing = true;
            let (replaces, body) = (state.id, state.body());
            drop(state);
            let weak = Rc::downgrade(self);
            self.notifier.show(replaces, SUMMARY, &body, Box::new(move |id| shown(&weak, id)));
        } else if state.id != 0 {
            let id = std::mem::take(&mut state.id);
            drop(state);
            self.notifier.close(id);
        }
    }
}

fn shown(weak: &Weak<EditErrors>, id: u32) {
    let Some(errors) = weak.upgrade() else { return };
    let stale = {
        let mut state = errors.state.borrow_mut();
        state.showing = false;
        state.id = id;
        std::mem::take(&mut state.stale)
    };
    if stale {
        errors.update();
    }
}

impl State {
    fn body(&self) -> String {
        let parts = self.failing.values().map(|error| {
            let lines: Vec<&str> = error.lines().take(MAX_LINES).collect();
            lines.join("\n")
        });
        parts.collect::<Vec<_>>().join("\n\n")
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::notifications::{Call, FakeNotifier};

    fn errors() -> (Rc<EditErrors>, Rc<FakeNotifier>) {
        let notifier = Rc::new(FakeNotifier::default());
        (EditErrors::new(notifier.clone()), notifier)
    }

    fn notify(replaces: u32, body: &str) -> Call {
        Call::Notify { replaces, summary: SUMMARY.into(), body: body.into() }
    }

    #[test]
    fn a_failure_shows_one_notification() {
        let (errors, notifier) = errors();
        errors.fail(Part::Config, "init.js:3: oops");
        notifier.answer(4);
        assert_eq!(notifier.calls(), [notify(0, "init.js:3: oops")]);
        let (errors, notifier) = self::errors();
        errors.fail(Part::Styles, "style.css:1: bad");
        assert_eq!(notifier.calls(), [notify(0, "style.css:1: bad")]);
    }

    #[test]
    fn notify_errors_false_shows_nothing_and_withdraws_what_shows() {
        let (errors, notifier) = errors();
        errors.set_enabled(false);
        errors.fail(Part::Config, "oops");
        assert_eq!(notifier.calls(), []);
        errors.set_enabled(true);
        notifier.answer(4);
        errors.set_enabled(false);
        assert_eq!(notifier.calls(), [notify(0, "oops"), Call::Close(4)]);
    }

    #[test]
    fn a_second_failure_replaces_the_first() {
        let (errors, notifier) = errors();
        errors.fail(Part::Config, "first");
        notifier.answer(4);
        errors.fail(Part::Config, "second");
        assert_eq!(notifier.calls(), [notify(0, "first"), notify(4, "second")]);
    }

    #[test]
    fn a_failure_while_showing_replaces_once_shown() {
        let (errors, notifier) = errors();
        errors.fail(Part::Config, "first");
        errors.fail(Part::Styles, "css");
        assert_eq!(notifier.waiting(), 1);
        notifier.answer(4);
        assert_eq!(notifier.calls(), [notify(0, "first"), notify(4, "first\n\ncss")]);
    }

    #[test]
    fn a_clean_reload_withdraws_it() {
        let (errors, notifier) = errors();
        errors.fail(Part::Config, "oops");
        notifier.answer(4);
        errors.clear(Part::Config);
        errors.clear(Part::Config);
        assert_eq!(notifier.calls(), [notify(0, "oops"), Call::Close(4)]);
    }

    #[test]
    fn fixed_before_shown_is_withdrawn_once_shown() {
        let (errors, notifier) = errors();
        errors.fail(Part::Config, "oops");
        errors.clear(Part::Config);
        notifier.answer(4);
        assert_eq!(notifier.calls(), [notify(0, "oops"), Call::Close(4)]);
    }

    #[test]
    fn it_stays_while_any_part_fails() {
        let (errors, notifier) = errors();
        errors.fail(Part::Config, "init");
        notifier.answer(4);
        errors.fail(Part::Styles, "css");
        notifier.answer(4);
        errors.clear(Part::Config);
        notifier.answer(4);
        assert_eq!(notifier.calls().last(), Some(&notify(4, "css")));
        errors.clear(Part::Styles);
        assert_eq!(notifier.calls().last(), Some(&Call::Close(4)));
    }

    #[test]
    fn long_errors_are_cut_short() {
        let (errors, notifier) = errors();
        errors.fail(Part::Config, "1\n2\n3\n4\n5\n6\n7\n8");
        assert_eq!(notifier.calls(), [notify(0, "1\n2\n3\n4\n5\n6")]);
    }

    #[test]
    fn freed_with_its_owner() {
        let (errors, notifier) = errors();
        errors.fail(Part::Config, "oops");
        let weak = Rc::downgrade(&errors);
        drop(errors);
        assert!(weak.upgrade().is_none());
        notifier.answer(4);
    }
}
