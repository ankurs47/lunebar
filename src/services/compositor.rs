// `svc.compositor` (services.md): the compositor's lists as service fields, republished whenever
// the backend sends a snapshot, and its commands as methods. Outputs and `mode` come with the
// backends that report them.
use std::rc::Rc;

use super::Service;
use super::published::Published;
use super::table::{Field, ItemMethod, Kind, Table};
use crate::compositor::Compositor;
use crate::compositor::command::Command;
use crate::compositor::items::{Window, Workspace};
use crate::engine::{HostError, Value};

static TABLE: Table = Table {
    fields: &[
        Field { name: "available", kind: Kind::Constant },
        Field { name: "name", kind: Kind::Constant },
        Field { name: "workspaces", kind: Kind::List },
        Field { name: "windows", kind: Kind::List },
        Field { name: "focused_workspace", kind: Kind::Item("workspaces") },
        Field { name: "focused_window", kind: Kind::Item("windows") },
        Field { name: "keyboard_layout", kind: Kind::Value },
        Field { name: "keyboard_layouts", kind: Kind::Value },
        Field { name: "overview", kind: Kind::Value },
    ],
    methods: &[
        "focus_workspace",
        "set_keyboard_layout_index",
        "next_keyboard_layout",
        "toggle_overview",
        "power_off_monitors",
        "quit",
    ],
    item_methods: &[
        ItemMethod { list: "workspaces", name: "focus", method: "focus_workspace" },
        ItemMethod { list: "windows", name: "focus", method: "focus_window" },
        ItemMethod { list: "windows", name: "close", method: "close_window" },
        ItemMethod { list: "windows", name: "move_to", method: "move_window" },
    ],
};

pub struct CompositorService {
    compositor: Rc<Compositor>,
    published: Rc<Published>,
}

impl CompositorService {
    pub fn new(compositor: Rc<Compositor>) -> Rc<Self> {
        let published = Published::new(&TABLE, values(&compositor));
        let service = Rc::new(Self { compositor, published });
        let weak = Rc::downgrade(&service);
        service.compositor.listen(move || {
            if let Some(s) = weak.upgrade() {
                s.published.publish(values(&s.compositor));
            }
        });
        service
    }

    pub fn compositor(&self) -> &Rc<Compositor> {
        &self.compositor
    }
}

impl Service for CompositorService {
    fn published(&self) -> &Rc<Published> {
        &self.published
    }

    fn call(&self, method: &str, args: &[Value]) -> Result<Value, HostError> {
        self.compositor.run(command(method, args)?).map_err(HostError::invalid)?;
        Ok(Value::Null)
    }
}

// The fields' values in the table's order.
fn values(c: &Compositor) -> Vec<Value> {
    let (workspaces, windows) = (c.workspaces(), c.windows());
    let focused_id = |id: Option<&String>| id.map_or(Value::Null, |id| id.as_str().into());
    let layouts = c.keyboard_layouts();
    vec![
        true.into(),
        c.name().into(),
        Value::Array(workspaces.iter().map(workspace).collect()),
        Value::Array(windows.iter().map(window).collect()),
        focused_id(workspaces.iter().find(|w| w.focused).map(|w| &w.id)),
        focused_id(windows.iter().find(|w| w.focused).map(|w| &w.id)),
        layouts.current_name().map_or(Value::Null, Value::from),
        Value::Array(layouts.names.iter().map(|n| n.as_str().into()).collect()),
        c.overview().into(),
    ]
}

fn workspace(w: &Workspace) -> Value {
    Value::object([
        ("id", w.id.as_str().into()),
        ("index", w.index.into()),
        ("name", optional(w.name.as_deref())),
        ("output", optional(w.output.as_deref())),
        ("active", w.active.into()),
        ("focused", w.focused.into()),
        ("urgent", w.urgent.into()),
    ])
}

fn window(w: &Window) -> Value {
    Value::object([
        ("id", w.id.as_str().into()),
        ("title", w.title.as_str().into()),
        ("app_id", w.app_id.as_str().into()),
        ("workspace", optional(w.workspace.as_deref())),
        ("output", optional(w.output.as_deref())),
        ("focused", w.focused.into()),
        ("urgent", w.urgent.into()),
        ("floating", w.floating.into()),
        ("fullscreen", w.fullscreen.into()),
        ("column", w.column.map_or(Value::Float(f64::NAN), Value::from)),
    ])
}

fn optional(s: Option<&str>) -> Value {
    s.map_or(Value::Null, Value::from)
}

// The command a method call names; ids are strings, as the lists give them.
fn command(method: &str, args: &[Value]) -> Result<Command, HostError> {
    let string = |i: usize| {
        args.get(i).and_then(Value::as_str).map(str::to_owned).ok_or_else(|| {
            HostError::invalid(format!("compositor: {method}: argument {} must be an id", i + 1))
        })
    };
    Ok(match method {
        "focus_workspace" => Command::FocusWorkspace(string(0)?),
        "focus_window" => Command::FocusWindow(string(0)?),
        "close_window" => Command::CloseWindow(string(0)?),
        "move_window" => Command::MoveWindow { window: string(0)?, workspace: string(1)? },
        "set_keyboard_layout_index" => {
            let index = args.first().and_then(Value::as_i64).and_then(|i| usize::try_from(i).ok());
            Command::SetKeyboardLayout(index.ok_or_else(|| {
                HostError::invalid("compositor: set_keyboard_layout_index: an index from 0")
            })?)
        }
        "next_keyboard_layout" => Command::NextKeyboardLayout,
        "toggle_overview" => Command::ToggleOverview,
        "power_off_monitors" => Command::PowerOffMonitors,
        "quit" => Command::Quit,
        _ => return Err(HostError::invalid(format!("compositor: no method '{method}'"))),
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::compositor::caps::{Cap, Caps};
    use crate::compositor::fake::Fake;

    fn faked(workspaces: Vec<Workspace>) -> (Rc<CompositorService>, Rc<Fake>) {
        let service = CompositorService::new(Compositor::new("generic", |_| None));
        let fake = Rc::new(Fake::default());
        let caps = Caps::of(&[Cap::Workspaces]);
        service.compositor.fake(fake.clone(), caps, workspaces, vec![]);
        (service, fake)
    }

    fn ws(id: &str, focused: bool) -> Workspace {
        Workspace { id: id.into(), index: 1, focused, ..Workspace::default() }
    }

    #[test]
    fn a_snapshot_republishes_the_lists_and_the_focused_item() {
        let (service, _) = faked(vec![ws("1", false), ws("2", true)]);
        let values = service.published.values();
        assert_eq!(*values.get("focused_workspace"), Value::from("2"));
        let Value::Array(list) = values.get("workspaces") else { panic!("a list") };
        assert_eq!(list.len(), 2);
        assert_eq!(*list[0].get("name"), Value::Null);
        assert_eq!(*values.get("focused_window"), Value::Null);
    }

    #[test]
    fn methods_run_commands_and_check_arguments() {
        let (service, fake) = faked(vec![]);
        assert_eq!(service.call("focus_workspace", &["3".into()]), Ok(Value::Null));
        assert_eq!(fake.take_commands(), [Command::FocusWorkspace("3".into())]);
        assert!(service.call("focus_workspace", &[]).is_err());
        assert!(service.call("nope", &[]).is_err());
        // Without caps.windows, the compositor refuses.
        assert!(service.call("focus_window", &["1".into()]).is_err());
        assert!(fake.take_commands().is_empty());
    }
}
