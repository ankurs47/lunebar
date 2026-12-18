// Bar windows (config.md, "Bars"): one layer-shell window per placement the runtime asks for. A
// window whose options didn't change survives a reload or an outputs change, so its exclusive zone
// never drops; the rest are made or taken down.
use std::collections::HashSet;

use gtk::prelude::*;
use gtk4_layer_shell::{Edge, KeyboardMode, Layer, LayerShell};

use crate::engine::{HostError, Value};

/// A bar's window, as the JS layer's `BarProvider` describes it.
#[derive(Clone, Debug, PartialEq)]
pub struct WindowOptions {
    pub name: String,
    pub bottom: bool,
    pub layer: Layer,
    /// 0 lets the content's natural height (CSS) decide.
    pub height: i32,
    pub exclusive: bool,
    pub namespace: String,
    pub classes: Vec<String>,
    /// Top, right, bottom, left.
    pub margin: [i32; 4],
    pub hide_on_fullscreen: bool,
}

/// One bar on one output: `main@DP-1`.
#[derive(Clone, Debug, PartialEq)]
pub struct Placement {
    pub key: String,
    pub output: String,
    pub window: WindowOptions,
}

impl Placement {
    pub fn from_value(v: &Value) -> Result<Self, HostError> {
        let text = |v: &Value, what: &str| {
            v.as_str().map(str::to_owned).ok_or_else(|| HostError::invalid(what.to_owned()))
        };
        let w = v.get("window");
        let int = |v: &Value| v.as_i64().and_then(|n| i32::try_from(n).ok()).unwrap_or(0);
        let layer = match w.get("layer").as_str() {
            Some("background") => Layer::Background,
            Some("bottom") => Layer::Bottom,
            Some("overlay") => Layer::Overlay,
            _ => Layer::Top,
        };
        let classes = w.strings("classes");
        let m = w.get("margin");
        Ok(Self {
            key: text(v.get("key"), "a placement has no key")?,
            output: text(v.get("output"), "a placement has no output")?,
            window: WindowOptions {
                name: text(w.get("name"), "a window has no name")?,
                bottom: w.get("position").as_str() == Some("bottom"),
                layer,
                height: int(w.get("height")),
                exclusive: w.get("exclusive").as_bool().unwrap_or(true),
                namespace: w.get("namespace").as_str().unwrap_or("lunebar").to_owned(),
                classes,
                margin: [
                    int(m.get("top")),
                    int(m.get("right")),
                    int(m.get("bottom")),
                    int(m.get("left")),
                ],
                hide_on_fullscreen: w.get("hide_on_fullscreen").as_bool().unwrap_or(false),
            },
        })
    }
}

/// What to do to go from the windows there are to the placements wanted.
#[derive(Debug, Default, PartialEq)]
pub struct Plan {
    /// Keys whose window stays as it is.
    pub keep: Vec<String>,
    /// Placements that need a new window (new, or changed options or output).
    pub create: Vec<Placement>,
    /// Keys whose window goes.
    pub remove: Vec<String>,
}

/// The plan for `current` windows (key, output, options) and the `wanted` placements. A key wanted
/// twice gets one window, from its first placement: a window per placement would leave the earlier
/// one open with nothing to close it.
pub fn plan(current: &[(String, String, WindowOptions)], wanted: &[Placement]) -> Plan {
    let mut plan = Plan::default();
    for (key, output, options) in current {
        let same =
            wanted.iter().any(|p| &p.key == key && &p.output == output && &p.window == options);
        if same { plan.keep.push(key.clone()) } else { plan.remove.push(key.clone()) }
    }
    let mut seen = HashSet::new();
    plan.create = wanted
        .iter()
        .filter(|p| !plan.keep.contains(&p.key) && seen.insert(p.key.as_str()))
        .cloned()
        .collect();
    plan
}

/// A layer-shell window anchored to its edge and across the output, unmapped until shown.
pub struct BarWindow {
    pub window: gtk::ApplicationWindow,
    pub output: String,
    pub options: WindowOptions,
    /// Whether the active runtime has filled it.
    pub has_content: bool,
}

impl BarWindow {
    pub fn new(app: &gtk::Application, placement: &Placement, monitor: &gtk::gdk::Monitor) -> Self {
        let options = &placement.window;
        let window = gtk::ApplicationWindow::new(app);
        window.init_layer_shell();
        window.set_namespace(Some(&options.namespace));
        window.set_monitor(Some(monitor));
        window.set_layer(options.layer);
        window.set_keyboard_mode(KeyboardMode::None);
        // Report a closed surface instead of letting gtk-layer-shell remap it on another output.
        window.set_respect_close(true);
        window.set_anchor(if options.bottom { Edge::Bottom } else { Edge::Top }, true);
        window.set_anchor(Edge::Left, true);
        window.set_anchor(Edge::Right, true);
        for (edge, margin) in
            [Edge::Top, Edge::Right, Edge::Bottom, Edge::Left].into_iter().zip(options.margin)
        {
            window.set_margin(edge, margin);
        }
        // The zone covers both vertical margins: the compositor adds the anchored edge's,
        // gtk-layer-shell's automatic zone the far edge's.
        if options.exclusive {
            window.auto_exclusive_zone_enable()
        } else {
            window.set_exclusive_zone(0)
        }
        // Without a height, 1 rather than GTK's 200 px default, so the window takes its content's
        // minimum height: whatever CSS gives it.
        window.set_default_size(-1, if options.height > 0 { options.height } else { 1 });
        // Added to the classes GTK gives a window, not assigned over them: replacing them left a
        // bar unmapped after its output was replugged on Sway.
        for class in &options.classes {
            window.add_css_class(class);
        }
        Self {
            window,
            output: placement.output.clone(),
            options: options.clone(),
            has_content: false,
        }
    }

    pub fn is_shown(&self) -> bool {
        self.window.is_visible()
    }

    /// Maps or unmaps the window; unmapped, its layer surface and exclusive zone go.
    pub fn show(&self, shown: bool) {
        if shown == self.is_shown() {
            return;
        }
        if shown { self.window.present() } else { self.window.set_visible(false) }
    }

    pub fn set_content(&self, widget: Option<&gtk::Widget>) {
        if let Some(w) = widget {
            crate::bridge::unparent(w);
        }
        self.window.set_child(widget);
    }

    /// Takes the window down: its content leaves first, so the runtime's widgets are freed at once.
    pub fn discard(self) {
        self.window.set_child(None::<&gtk::Widget>);
        self.window.destroy();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn placement(key: &str, output: &str, height: i32) -> Placement {
        Placement {
            key: key.into(),
            output: output.into(),
            window: WindowOptions {
                name: key.split('@').next().unwrap().into(),
                bottom: false,
                layer: Layer::Top,
                height,
                exclusive: true,
                namespace: "lunebar".into(),
                classes: vec!["bar".into()],
                margin: [0; 4],
                hide_on_fullscreen: false,
            },
        }
    }

    fn current(p: &Placement) -> (String, String, WindowOptions) {
        (p.key.clone(), p.output.clone(), p.window.clone())
    }

    #[test]
    fn unchanged_windows_stay_changed_ones_are_replaced() {
        let (a, b) = (placement("main@DP-1", "DP-1", 30), placement("main@DP-2", "DP-2", 30));
        let taller = placement("main@DP-2", "DP-2", 40);
        let new = placement("side@DP-1", "DP-1", 20);
        let p = plan(&[current(&a), current(&b)], &[a.clone(), taller.clone(), new.clone()]);
        assert_eq!(p.keep, ["main@DP-1"]);
        assert_eq!(p.remove, ["main@DP-2"]);
        assert_eq!(p.create, [taller, new]);
    }

    #[test]
    fn a_key_wanted_twice_is_created_once() {
        let (first, again) =
            (placement("main@DP-1", "DP-1", 30), placement("main@DP-1", "DP-1", 40));
        let p = plan(&[], &[first.clone(), again]);
        assert_eq!(p.create, [first]);
    }

    #[test]
    fn placements_parse_from_the_js_layer() {
        let v = Value::object([
            ("key", "main@DP-1".into()),
            ("output", "DP-1".into()),
            (
                "window",
                Value::object([
                    ("name", "main".into()),
                    ("position", "bottom".into()),
                    ("layer", "overlay".into()),
                    ("height", 30.into()),
                    ("exclusive", false.into()),
                    ("namespace", "x".into()),
                    ("classes", vec!["bar", "main"].into()),
                    ("margin", Value::object([("top", 4.into()), ("left", 8.into())])),
                    ("hide_on_fullscreen", true.into()),
                ]),
            ),
        ]);
        let p = Placement::from_value(&v).unwrap();
        assert!(p.window.bottom && !p.window.exclusive && p.window.hide_on_fullscreen);
        assert_eq!(
            (p.window.layer, p.window.height, p.window.margin),
            (Layer::Overlay, 30, [4, 0, 0, 8])
        );
        assert!(Placement::from_value(&Value::Null).is_err());
    }
}
