// GTK window, style, icon and app test helpers for JS tests (`lunebar --test`).
use std::cell::RefCell;
use std::rc::Rc;

use gtk::gio;
use gtk::prelude::*;
use gtk4_layer_shell::{Edge, LayerShell};

use crate::app::styles::Styles;
use crate::bridge::{Bridge, Handle, Widget};
use crate::ui::icons::apps::AppEntry;
use crate::value::{HostError, Value};

#[derive(Default)]
pub(super) struct Ui {
    styles: RefCell<Option<Styles>>,
}

impl Ui {
    pub(super) fn load_styles(&self, config_dir: String) -> Result<Value, HostError> {
        let display =
            gtk::gdk::Display::default().ok_or_else(|| HostError::failed("no display"))?;
        let dir = std::path::PathBuf::from(config_dir);
        let errors = Rc::new(RefCell::new(Vec::new()));
        let sink = errors.clone();
        // The old sheets come off the display before the new ones go on.
        *self.styles.borrow_mut() = None;
        *self.styles.borrow_mut() =
            Some(Styles::new(&display, &dir, move |e| *sink.borrow_mut() = e.to_vec()));
        Ok(Value::Array(errors.borrow().iter().cloned().map(Value::from).collect()))
    }
}

pub(super) fn test_window(
    b: &Bridge,
    widget: u32,
    width: Option<u32>,
    height: Option<u32>,
) -> Result<Value, HostError> {
    let window = gtk::Window::new();
    window.init_layer_shell();
    window.set_anchor(Edge::Top, true);
    if let Some(w) = width {
        let h = height
            .ok_or_else(|| HostError::invalid("argument 3: expected a whole number, got null"))?;
        let size = |v: u32| i32::try_from(v).map_err(|e| HostError::invalid(e.to_string()));
        window.set_default_size(size(w)?, size(h)?);
    }
    window.set_child(Some(&b.widget(widget)?));
    window.present();
    Ok(b.handles().insert(Handle::new(Widget(window.upcast()))).into())
}

pub(super) fn minimum_width(b: &Bridge, widget: u32) -> Result<Value, HostError> {
    let (minimum, ..) = b.widget(widget)?.measure(gtk::Orientation::Horizontal, -1);
    Ok(i64::from(minimum).into())
}

pub(super) fn keyboard_mode(b: &Bridge, widget: u32) -> Result<Value, HostError> {
    let widget = b.widget(widget)?;
    let popover = widget.ancestor(gtk::Popover::static_type());
    let root = popover.and_then(|p| p.parent()).unwrap_or(widget).root();
    let window = root.and_downcast::<gtk::Window>().filter(|w| w.is_layer_window());
    Ok(window.map_or(Value::Null, |w| crate::bridge::ui::mode_name(&w).into()))
}

pub(super) fn fake_apps(b: &Bridge, apps: &Value) -> Result<Value, HostError> {
    b.apps().fake(apps.items().iter().map(app).collect());
    Ok(Value::Null)
}

pub(super) fn icon_shown(b: &Bridge, image: u32) -> Result<Value, HostError> {
    let image = b.widget(image)?.downcast::<gtk::Image>().ok();
    Ok(image.as_ref().map_or(Value::Null, image_icon_shown))
}

pub(super) fn picture_shown(b: &Bridge, picture: u32) -> Result<Value, HostError> {
    let picture = b.widget(picture)?.downcast::<gtk::Picture>().ok();
    let width = picture.and_then(|p| p.paintable()).map(|p| p.intrinsic_width());
    Ok(width.map_or(Value::Null, |w| i64::from(w).into()))
}

pub(super) fn icon_theme_has(name: &str) -> Result<Value, HostError> {
    let display = gtk::gdk::Display::default().ok_or_else(|| HostError::failed("no display"))?;
    Ok(gtk::IconTheme::for_display(&display).has_icon(name).into())
}

fn app(v: &Value) -> AppEntry {
    let action =
        |a: &Value| (a.string("id").unwrap_or_default(), a.string("name").unwrap_or_default());
    AppEntry {
        id: v.string("id").unwrap_or_default(),
        name: v.string("name").unwrap_or_default(),
        icon: v.string("icon"),
        wm_class: v.string("wm_class"),
        actions: v.get("actions").items().iter().map(action).collect(),
    }
}

// `{ kind: 'icon_name', value: 'firefox' }`, `'file'` with a path, `'glyph'` with the paintable's
// type, or `'empty'`.
fn image_icon_shown(image: &gtk::Image) -> Value {
    let (kind, value): (&str, Value) = match image.storage_type() {
        gtk::ImageType::IconName => ("icon_name", image.icon_name().map(|n| n.to_string()).into()),
        gtk::ImageType::Gicon => {
            let path = image
                .gicon()
                .and_downcast::<gio::FileIcon>()
                .and_then(|i| i.file().path())
                .map(|p| p.to_string_lossy().into_owned());
            ("file", path.into())
        }
        gtk::ImageType::Paintable => {
            ("glyph", image.paintable().map(|p| p.type_().name().to_owned()).into())
        }
        _ => ("empty", Value::Null),
    };
    Value::object([("kind", kind.into()), ("value", value)])
}
