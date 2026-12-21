// The compositor's lists (services.md, `svc.compositor`): the same fields whatever the backend.
// A field the backend can't fill is `None`.
use std::cell::{Ref, RefCell};
use std::rc::Rc;

use crate::services::core::source::Notifier;

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Workspace {
    /// The compositor's id.
    pub id: String,
    /// 1-based position on its output.
    pub index: u32,
    pub name: Option<String>,
    /// The output's connector name.
    pub output: Option<String>,
    /// Shown on its output.
    pub active: bool,
    pub focused: bool,
    pub urgent: bool,
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Window {
    pub id: String,
    pub title: String,
    pub app_id: String,
    /// The workspace's id.
    pub workspace: Option<String>,
    pub output: Option<String>,
    pub focused: bool,
    pub urgent: bool,
    pub floating: bool,
    pub fullscreen: bool,
    /// Position in a scrolling layout.
    pub column: Option<u32>,
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct KeyboardLayouts {
    pub names: Vec<String>,
    /// Index into `names` of the active layout.
    pub current: Option<usize>,
}

impl KeyboardLayouts {
    /// The active layout's name.
    pub fn current_name(&self) -> Option<&str> {
        self.current.and_then(|i| self.names.get(i)).map(String::as_str)
    }
}

/// Everything a backend reports, as of one moment. A backend publishes it whole, so a reader never
/// sees the workspaces of one snapshot with the windows of another. What a backend can't fill
/// stays at its default.
#[derive(Clone, Debug, Default, PartialEq)]
pub(crate) struct Lists {
    pub workspaces: Vec<Workspace>,
    pub windows: Vec<Window>,
    pub keyboard_layouts: KeyboardLayouts,
    /// The binding mode or submap; `None` for the default.
    pub mode: Option<String>,
    /// Niri's overview is open.
    pub overview: bool,
}

/// The lists a backend fills, outliving the runtimes that read them.
#[derive(Default)]
pub struct Items {
    lists: RefCell<Lists>,
    notifier: Notifier,
}

impl Items {
    /// Calls `f` after each snapshot, in place of the previous listener. The one listener is
    /// `svc.compositor`'s, made once per process, which fans changes out to every runtime; a
    /// runtime never listens here itself.
    pub fn listen(&self, f: impl Fn() + 'static) {
        self.notifier.listen(Rc::new(f));
    }

    /// Replaces the lists with a complete snapshot and tells the listener. Nothing may hold a
    /// borrow of a list across this.
    pub(crate) fn publish(&self, lists: Lists) {
        *self.lists.borrow_mut() = lists;
        self.changed();
    }

    /// Tells the listener the lists, or what gates them, may have changed.
    pub(super) fn changed(&self) {
        self.notifier.notify();
    }

    pub fn keyboard_layouts(&self) -> KeyboardLayouts {
        self.lists.borrow().keyboard_layouts.clone()
    }

    /// Niri's overview is open.
    pub fn overview(&self) -> bool {
        self.lists.borrow().overview
    }

    /// The binding mode or submap; `None` for the default.
    pub fn mode(&self) -> Option<String> {
        self.lists.borrow().mode.clone()
    }

    pub fn workspaces(&self) -> Ref<'_, Vec<Workspace>> {
        Ref::map(self.lists.borrow(), |lists| &lists.workspaces)
    }

    pub fn windows(&self) -> Ref<'_, Vec<Window>> {
        Ref::map(self.lists.borrow(), |lists| &lists.windows)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_publish_replaces_every_list_before_the_listener_runs() {
        let items = Rc::new(Items::default());
        let seen = Rc::new(RefCell::new(Vec::new()));
        let (reader, log) = (Rc::downgrade(&items), seen.clone());
        items.listen(move || {
            if let Some(items) = reader.upgrade() {
                log.borrow_mut().push((
                    items.workspaces().len(),
                    items.windows().len(),
                    items.mode(),
                ));
            }
        });
        items.publish(Lists {
            workspaces: vec![Workspace::default()],
            windows: vec![Window::default(), Window::default()],
            mode: Some("resize".into()),
            ..Lists::default()
        });
        items.publish(Lists { windows: vec![Window::default()], ..Lists::default() });
        assert_eq!(*seen.borrow(), [(1, 2, Some("resize".to_owned())), (0, 1, None)]);
    }
}
