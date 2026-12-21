// The failed-edit notification (diagnostics.md, "Failed-edit notification"): one desktop
// notification while the config or a stylesheet fails to load. It names every failing part, is
// replaced as they change, and is withdrawn once none fails.
use std::cell::RefCell;
use std::collections::BTreeMap;
use std::rc::{Rc, Weak};

use crate::platform::dbus::notifier::Notifier;

const SUMMARY: &str = "Lunebar: an edit didn't load";
/// The most lines of one part's error the notification shows; the log has them all.
const MAX_LINES: usize = 6;

/// What can fail to load on its own.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
enum Part {
    Config,
    Styles,
}

pub(super) struct EditErrors {
    notifier: Rc<dyn Notifier>,
    state: RefCell<State>,
}

#[derive(Default)]
struct State {
    /// Each failing part's error.
    failing: BTreeMap<Part, String>,
    /// `notify_errors` of the running config; `None` until a config has reported, which holds
    /// what fails meanwhile (the styles load first), so a config turning it off never flashes one.
    notify: Option<bool>,
    /// The notification shown, 0 for none.
    id: u32,
    /// A `show` waits for its id; changes meanwhile wait for it, so it's replaced, not doubled.
    showing: bool,
    /// What's shown, or being shown, is out of date.
    stale: bool,
}

impl EditErrors {
    pub(super) fn new(notifier: Rc<dyn Notifier>) -> Rc<Self> {
        Rc::new(Self { notifier, state: RefCell::default() })
    }

    /// A config runs, with its `notify_errors`; `error` is the user's config's when the default
    /// runs in its place (at startup). One change, so it never shows what it's about to withdraw.
    pub(super) fn config_ran(self: &Rc<Self>, notify_errors: bool, error: Option<&str>) {
        self.change(|state| {
            let notify = state.notify.replace(notify_errors) != Some(notify_errors);
            let failure = match error {
                Some(error) => {
                    state.failing.insert(Part::Config, error.to_owned()).is_none_or(|e| e != error)
                }
                None => state.failing.remove(&Part::Config).is_some(),
            };
            notify || failure
        });
    }

    /// No config runs from this load; the running one's `notify_errors` stays, on if none has.
    pub(super) fn config_failed(self: &Rc<Self>, error: &str) {
        self.change(|state| {
            state.notify.get_or_insert(true);
            state.failing.insert(Part::Config, error.to_owned());
            true
        });
    }

    /// The stylesheets' parse errors, empty once they all parse.
    pub(super) fn styles_parsed(self: &Rc<Self>, errors: &[String]) {
        self.change(|state| match errors {
            [] => state.failing.remove(&Part::Styles).is_some(),
            _ => {
                state.failing.insert(Part::Styles, errors.join("\n"));
                true
            }
        });
    }

    // Applies `f`, and updates the notification if it says something changed.
    fn change(self: &Rc<Self>, f: impl FnOnce(&mut State) -> bool) {
        let changed = f(&mut self.state.borrow_mut());
        if changed {
            self.update();
        }
    }

    // Shows what fails in place of what's shown, or withdraws it once nothing does.
    fn update(self: &Rc<Self>) {
        let mut state = self.state.borrow_mut();
        if state.showing {
            state.stale = true;
        } else if state.notify == Some(true) && !state.failing.is_empty() {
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

    fn css(errors: &[&str]) -> Vec<String> {
        errors.iter().map(|&e| e.to_owned()).collect()
    }

    /// A tracker whose running config has `notify_errors` on, and nothing failing.
    fn running() -> (Rc<EditErrors>, Rc<FakeNotifier>) {
        let (errors, notifier) = errors();
        errors.config_ran(true, None);
        (errors, notifier)
    }

    #[test]
    fn a_failure_shows_one_notification() {
        let (errors, notifier) = running();
        errors.config_failed("init.js:3: oops");
        assert_eq!(notifier.calls(), [notify(0, "init.js:3: oops")]);
        let (errors, notifier) = running();
        errors.styles_parsed(&css(&["style.css:1: bad", "style.css:2: worse"]));
        assert_eq!(notifier.calls(), [notify(0, "style.css:1: bad\nstyle.css:2: worse")]);
    }

    #[test]
    fn a_broken_init_js_at_startup_shows_one() {
        let (errors, notifier) = errors();
        errors.config_ran(true, Some("init.js:1: oops"));
        assert_eq!(notifier.calls(), [notify(0, "init.js:1: oops")]);
    }

    #[test]
    fn nothing_loaded_at_all_shows_one() {
        let (errors, notifier) = errors();
        errors.config_failed("boot");
        assert_eq!(notifier.calls(), [notify(0, "boot")]);
    }

    #[test]
    fn styles_failing_before_a_config_ran_wait_for_its_notify_errors() {
        let (errors, notifier) = errors();
        errors.styles_parsed(&css(&["style.css:1: bad"]));
        assert_eq!(notifier.calls(), []);
        errors.config_ran(false, None);
        assert_eq!(notifier.calls(), []);
        let (errors, notifier) = self::errors();
        errors.styles_parsed(&css(&["style.css:1: bad"]));
        errors.config_ran(true, None);
        assert_eq!(notifier.calls(), [notify(0, "style.css:1: bad")]);
    }

    #[test]
    fn notify_errors_false_shows_nothing_and_withdraws_what_shows() {
        let (errors, notifier) = errors();
        errors.config_ran(false, None);
        errors.config_failed("oops");
        assert_eq!(notifier.calls(), []);
        errors.config_ran(true, Some("oops"));
        notifier.answer(4);
        errors.config_ran(false, Some("oops"));
        assert_eq!(notifier.calls(), [notify(0, "oops"), Call::Close(4)]);
    }

    #[test]
    fn turning_notify_errors_on_with_the_fix_shows_nothing() {
        let (errors, notifier) = errors();
        errors.config_ran(false, None);
        errors.config_failed("oops");
        errors.config_ran(true, None);
        assert_eq!(notifier.calls(), []);
    }

    #[test]
    fn turning_it_off_with_the_fix_only_withdraws() {
        let (errors, notifier) = running();
        errors.config_failed("init");
        notifier.answer(4);
        errors.styles_parsed(&css(&["css"]));
        notifier.answer(4);
        errors.config_ran(false, None);
        assert_eq!(notifier.calls().last(), Some(&Call::Close(4)));
        assert_eq!(notifier.calls().len(), 3);
    }

    #[test]
    fn a_second_failure_replaces_the_first() {
        let (errors, notifier) = running();
        errors.config_failed("first");
        notifier.answer(4);
        errors.config_failed("second");
        assert_eq!(notifier.calls(), [notify(0, "first"), notify(4, "second")]);
    }

    #[test]
    fn a_failure_while_showing_replaces_once_shown() {
        let (errors, notifier) = running();
        errors.config_failed("first");
        errors.styles_parsed(&css(&["css"]));
        assert_eq!(notifier.waiting(), 1);
        notifier.answer(4);
        assert_eq!(notifier.calls(), [notify(0, "first"), notify(4, "first\n\ncss")]);
    }

    #[test]
    fn a_clean_reload_withdraws_it() {
        let (errors, notifier) = running();
        errors.config_failed("oops");
        notifier.answer(4);
        errors.config_ran(true, None);
        errors.config_ran(true, None);
        assert_eq!(notifier.calls(), [notify(0, "oops"), Call::Close(4)]);
    }

    #[test]
    fn fixed_before_shown_is_withdrawn_once_shown() {
        let (errors, notifier) = running();
        errors.config_failed("oops");
        errors.config_ran(true, None);
        notifier.answer(4);
        assert_eq!(notifier.calls(), [notify(0, "oops"), Call::Close(4)]);
    }

    #[test]
    fn it_stays_while_any_part_fails() {
        let (errors, notifier) = running();
        errors.config_failed("init");
        notifier.answer(4);
        errors.styles_parsed(&css(&["css"]));
        notifier.answer(4);
        errors.config_ran(true, None);
        notifier.answer(4);
        assert_eq!(notifier.calls().last(), Some(&notify(4, "css")));
        errors.styles_parsed(&[]);
        assert_eq!(notifier.calls().last(), Some(&Call::Close(4)));
    }

    #[test]
    fn long_errors_are_cut_short() {
        let (errors, notifier) = running();
        errors.config_failed("1\n2\n3\n4\n5\n6\n7\n8");
        assert_eq!(notifier.calls(), [notify(0, "1\n2\n3\n4\n5\n6")]);
    }

    #[test]
    fn freed_with_its_owner() {
        let (errors, notifier) = running();
        errors.config_failed("oops");
        let weak = Rc::downgrade(&errors);
        drop(errors);
        assert!(weak.upgrade().is_none());
        notifier.answer(4);
    }
}
