// Host functions for icons and apps (icons.md, api.md "Apps"). The JS layer resolves a `bar.icon`
// reference through the config's `icons` settings to one of a few kinds, and `show_icon` puts that
// in a GtkImage: a theme name, a file, a glyph, or an app, looked up here.
use std::cell::RefCell;
use std::collections::HashMap;
use std::path::PathBuf;
use std::rc::{Rc, Weak};

use gtk::prelude::*;
use gtk::{gio, glib};

use super::{Bridge, add};
use crate::engine::{Args, Host, HostError, Value};
use crate::icons::apps::{self, AppEntry};
use crate::icons::{APP_GENERIC, Overrides, glyph};

/// A runtime's icon state: its config's override folder, and the images waiting on an app lookup.
pub(super) struct Icons {
    overrides: Rc<Overrides>,
    /// The app each image waits for, by widget id; a later `show_icon` replaces or clears it.
    waiting: Rc<RefCell<HashMap<u32, String>>>,
}

impl Icons {
    pub(super) fn new(dir: PathBuf) -> Self {
        Self { overrides: Rc::new(Overrides::new(dir)), waiting: Rc::default() }
    }
}

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    // show_icon(image, kind, value): kind is 'none', 'theme', 'file', 'glyph' or 'app'.
    add(host, weak, "show_icon", show_icon);
    // glyph_covered(codepoint): an installed font has it.
    host.add("glyph_covered", |args| {
        let codepoint = args.u32(0)?;
        Ok((gtk::is_initialized() && glyph_covered(codepoint)).into())
    });
    // app_lookup(app_id, token, callback): the app's entry, or null.
    add(host, weak, "app_lookup", |b, args| {
        let app_id = args.string(0)?;
        let apps = b.options.services.apps().clone();
        b.spawn_call(args.u32(2)?, args.u32(1)?, async move {
            Ok(apps.lookup(&app_id).await.as_ref().map_or(Value::Null, entry_value))
        });
        Ok(Value::Null)
    });
    // app_launch(id, action): starts the app, or its desktop action when `action` isn't null.
    host.add("app_launch", |args| {
        let display = gtk::gdk::Display::default()
            .ok_or_else(|| HostError::failed("no display to launch apps on"))?;
        let context = display.app_launch_context();
        let action = args.opt_string(1)?;
        apps::launch(&args.string(0)?, action.as_deref(), context.upcast_ref())
            .map_err(HostError::failed)?;
        Ok(Value::Null)
    });
}

fn show_icon(b: &Rc<Bridge>, args: Args) -> Result<Value, HostError> {
    let id = args.u32(0)?;
    let image = b
        .widget(id)?
        .downcast::<gtk::Image>()
        .map_err(|w| HostError::invalid(format!("show_icon: {} isn't an image", w.type_())))?;
    b.icons.waiting.borrow_mut().remove(&id);
    let overrides = &b.icons.overrides;
    match args.string(1)?.as_str() {
        "none" => image.clear(),
        "theme" => show_named(&image, &args.string(2)?, overrides),
        "file" => image.set_from_gicon(&gio::FileIcon::new(&gio::File::for_path(args.string(2)?))),
        "glyph" => {
            let character = char::from_u32(args.u32(2)?)
                .ok_or_else(|| HostError::invalid("show_icon: not a codepoint"))?;
            image.set_paintable(Some(&glyph::Glyph::new(character, &image.pango_context())));
        }
        "app" => show_app(b, id, &image, args.string(2)?),
        other => return Err(HostError::invalid(format!("show_icon: no kind '{other}'"))),
    }
    Ok(Value::Null)
}

// The app's icon at once if the apps have been read; else the generic one until they are.
fn show_app(b: &Rc<Bridge>, id: u32, image: &gtk::Image, app_id: String) {
    let apps = b.options.services.apps().clone();
    let overrides = b.icons.overrides.clone();
    if let Some(entry) = apps.lookup_now(&app_id) {
        return show_entry(image, entry.as_ref(), &app_id, &overrides);
    }
    image.set_icon_name(Some(APP_GENERIC));
    b.icons.waiting.borrow_mut().insert(id, app_id.clone());
    let (waiting, image) = (b.icons.waiting.clone(), image.downgrade());
    glib::spawn_future_local(async move {
        let entry = apps.lookup(&app_id).await;
        if waiting.borrow().get(&id) != Some(&app_id) {
            return;
        }
        waiting.borrow_mut().remove(&id);
        if let Some(image) = image.upgrade() {
            show_entry(&image, entry.as_ref(), &app_id, &overrides);
        }
    });
}

// The entry's icon, else an icon named after the app id, else the generic app icon.
fn show_entry(image: &gtk::Image, entry: Option<&AppEntry>, app_id: &str, overrides: &Overrides) {
    let theme = gtk::IconTheme::for_display(&image.display());
    let icon = entry.and_then(|e| e.icon.as_deref());
    // A path the entry names may be gone (an uninstalled Flatpak); then it's as if it had none.
    let path = icon.filter(|i| i.starts_with('/'));
    if let Some(path) = path.filter(|p| std::path::Path::new(p).is_file()) {
        return image.set_from_gicon(&gio::FileIcon::new(&gio::File::for_path(path)));
    }
    let named = [icon.filter(|_| path.is_none()), Some(app_id)]
        .into_iter()
        .flatten()
        .find(|name| overrides.file(name).is_some() || theme.has_icon(name));
    show_named(image, named.unwrap_or(APP_GENERIC), overrides);
}

// A theme icon, unless the config's icons/ folder has a file by that name.
fn show_named(image: &gtk::Image, name: &str, overrides: &Overrides) {
    match overrides.file(name) {
        Some(path) => image.set_from_gicon(&gio::FileIcon::new(&gio::File::for_path(path))),
        None => image.set_icon_name(Some(name)),
    }
}

fn glyph_covered(codepoint: u32) -> bool {
    thread_local! {
        static CONTEXT: gtk::pango::Context = gtk::Label::new(None).pango_context();
    }
    CONTEXT.with(|context| glyph::covered(context, codepoint))
}

/// `{ id, name, icon, actions: [{ id, name }] }`.
fn entry_value(entry: &AppEntry) -> Value {
    let actions = entry.actions.iter().map(|(id, name)| {
        Value::object([("id", id.as_str().into()), ("name", name.as_str().into())])
    });
    Value::object([
        ("id", entry.id.as_str().into()),
        ("name", entry.name.as_str().into()),
        ("icon", entry.icon.as_deref().map_or(Value::Null, Value::from)),
        ("actions", Value::Array(actions.collect())),
    ])
}
