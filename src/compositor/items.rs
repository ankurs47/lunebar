// The compositor's lists (services.md, `svc.compositor`): the same fields whatever the backend.
// A field the backend can't fill is `None`.
use std::cell::{Cell, Ref, RefCell};
use std::rc::Rc;

use crate::source::Notifier;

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

/// The lists a backend fills, outliving the runtimes that read them. A backend sets what changed,
/// then calls `changed()` once for the whole snapshot.
#[derive(Default)]
pub struct Items {
    workspaces: RefCell<Vec<Workspace>>,
    windows: RefCell<Vec<Window>>,
    keyboard_layouts: RefCell<KeyboardLayouts>,
    overview: Cell<bool>,
    mode: RefCell<Option<String>>,
    notifier: Notifier,
}

impl Items {
    /// Calls `f` after each snapshot, in place of the previous listener. The one listener is
    /// `svc.compositor`'s, made once per process, which fans changes out to every runtime; a
    /// runtime never listens here itself.
    pub fn listen(&self, f: impl Fn() + 'static) {
        self.notifier.listen(Rc::new(f));
    }

    /// Tells the listener a snapshot is complete.
    pub fn changed(&self) {
        self.notifier.notify();
    }

    pub fn keyboard_layouts(&self) -> KeyboardLayouts {
        self.keyboard_layouts.borrow().clone()
    }

    pub fn set_keyboard_layouts(&self, layouts: KeyboardLayouts) {
        *self.keyboard_layouts.borrow_mut() = layouts;
    }

    /// Niri's overview is open.
    pub fn overview(&self) -> bool {
        self.overview.get()
    }

    pub fn set_overview(&self, open: bool) {
        self.overview.set(open);
    }

    /// The binding mode or submap; `None` for the default.
    pub fn mode(&self) -> Option<String> {
        self.mode.borrow().clone()
    }

    pub fn set_mode(&self, mode: Option<String>) {
        *self.mode.borrow_mut() = mode;
    }

    pub fn workspaces(&self) -> Ref<'_, Vec<Workspace>> {
        self.workspaces.borrow()
    }

    pub fn windows(&self) -> Ref<'_, Vec<Window>> {
        self.windows.borrow()
    }

    pub fn set_workspaces(&self, workspaces: Vec<Workspace>) {
        *self.workspaces.borrow_mut() = workspaces;
    }

    pub fn set_windows(&self, windows: Vec<Window>) {
        *self.windows.borrow_mut() = windows;
    }
}
