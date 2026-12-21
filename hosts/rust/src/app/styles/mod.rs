// Lunebar's CSS on the display (theming.md, "What sits under Lunebar's CSS"), lowest first: the base
// stylesheet, the default theme's palette, the theme, and the config folder's `style.css`, each in a
// provider of its own above gtk.css, all following the system's colour scheme. A file changing, or
// one it imports, reloads it in place; a new theme swaps the theme's provider.
mod imports;
pub mod stylesheet;

use std::cell::RefCell;
use std::path::{Path, PathBuf};
use std::rc::{Rc, Weak};

use gtk::gdk;
use gtk::prelude::*;

use crate::host::files::FileWatch;
use crate::platform::guard::Handlers;
use stylesheet::{Source, Stylesheet, apply_color_scheme};

const USER: u32 = gtk::STYLE_PROVIDER_PRIORITY_USER;
const BASE: (&str, u32) = ("data/style/base.css", USER + 1);
const PALETTE: (&str, u32) = ("data/themes/default/theme.css", USER + 2);
const THEME_PRIORITY: u32 = USER + 3;
const USER_PRIORITY: u32 = USER + 4;

/// The stylesheets on the display, reloaded as their files change.
pub struct Styles {
    inner: Rc<Inner>,
}

struct Inner {
    display: gdk::Display,
    config_dir: PathBuf,
    sheets: RefCell<Sheets>,
    watch: RefCell<Option<FileWatch>>,
    scheme_handler: RefCell<Option<Handlers<gtk::Settings>>>,
    /// Told the sheets' parse errors whenever they change; empty once all parse.
    on_errors: OnErrors,
    reported: RefCell<Vec<String>>,
}

type OnErrors = Box<dyn Fn(&[String])>;

struct Sheets {
    base: Option<Stylesheet>,
    palette: Stylesheet,
    theme: Option<Stylesheet>,
    user: Stylesheet,
}

impl Sheets {
    fn all(&mut self) -> impl Iterator<Item = &mut Stylesheet> {
        self.base
            .iter_mut()
            .chain([&mut self.palette])
            .chain(self.theme.iter_mut())
            .chain([&mut self.user])
    }
}

impl Styles {
    /// The base, the palette and `style.css`, before any bar appears, so bars first show styled.
    /// `on_errors` is told the parse errors whenever they change.
    pub fn new(
        display: &gdk::Display,
        config_dir: &Path,
        on_errors: impl Fn(&[String]) + 'static,
    ) -> Self {
        let sheets = Sheets {
            base: Some(Stylesheet::new(Source::BuiltIn(BASE.0), BASE.1, false)),
            palette: Stylesheet::new(Source::BuiltIn(PALETTE.0), PALETTE.1, false),
            theme: None,
            user: Stylesheet::new(Source::File(config_dir.join("style.css")), USER_PRIORITY, true),
        };
        let inner = Rc::new(Inner {
            display: display.clone(),
            config_dir: config_dir.to_owned(),
            sheets: RefCell::new(sheets),
            watch: RefCell::new(None),
            scheme_handler: RefCell::new(None),
            on_errors: Box::new(on_errors),
            reported: RefCell::default(),
        });
        let weak = Rc::downgrade(&inner);
        *inner.watch.borrow_mut() = Some(FileWatch::new(move |paths| reload(&weak, &paths)));
        inner.follow_color_scheme();
        for sheet in inner.sheets.borrow_mut().all() {
            sheet.load(display, config_dir);
        }
        inner.watch_files();
        inner.report_errors();
        Self { inner }
    }

    /// The running config's theme and whether the base stylesheet goes under it.
    pub fn configure(&self, theme: &str, base_style: bool) {
        let inner = &self.inner;
        {
            let mut sheets = inner.sheets.borrow_mut();
            set_base(&mut sheets, base_style, inner);
            set_theme(&mut sheets, theme, inner);
        }
        inner.watch_files();
        inner.report_errors();
    }
}

fn set_base(sheets: &mut Sheets, wanted: bool, inner: &Inner) {
    match (&mut sheets.base, wanted) {
        (Some(base), false) => {
            base.unload(&inner.display);
            sheets.base = None;
        }
        (None, true) => {
            let mut base = Stylesheet::new(Source::BuiltIn(BASE.0), BASE.1, false);
            base.load(&inner.display, &inner.config_dir);
            sheets.base = Some(base);
        }
        _ => {}
    }
}

// The theme's stylesheet over the palette; none for the built-in default, which the palette
// already is. An unknown theme keeps the current one.
fn set_theme(sheets: &mut Sheets, name: &str, inner: &Inner) {
    let Some(source) = theme_source(&inner.config_dir, name) else {
        let message = format!(
            "theme '{name}': no themes/{name}/theme.css in the config folder, and no built-in theme of that name"
        );
        return crate::platform::log::console(log::Level::Error, "config", None, None, 0, &message);
    };
    let wanted = (source != Source::BuiltIn(PALETTE.0)).then_some(source);
    if sheets.theme.as_ref().map(|t| &t.source) == wanted.as_ref() {
        return;
    }
    if let Some(mut old) = sheets.theme.take() {
        old.unload(&inner.display);
    }
    sheets.theme = wanted.map(|source| {
        let mut sheet = Stylesheet::new(source, THEME_PRIORITY, false);
        sheet.load(&inner.display, &inner.config_dir);
        sheet
    });
}

/// The theme `name`'s entry file: the config folder's before a built-in one.
fn theme_source(config_dir: &Path, name: &str) -> Option<Source> {
    let user = config_dir.join("themes").join(name).join("theme.css");
    if user.exists() {
        return Some(Source::File(user));
    }
    crate::embedded_file(&format!("data/themes/{name}/theme.css"))
        .map(|(path, _)| Source::BuiltIn(path))
}

impl Inner {
    fn follow_color_scheme(self: &Rc<Self>) {
        let Some(settings) = gtk::Settings::default() else { return };
        let weak = Rc::downgrade(self);
        let id = settings.connect_notify_local(Some("gtk-interface-color-scheme"), move |_, _| {
            if let Some(inner) = weak.upgrade() {
                inner
                    .sheets
                    .borrow_mut()
                    .all()
                    .filter_map(|s| s.provider.as_ref())
                    .for_each(apply_color_scheme);
            }
        });
        *self.scheme_handler.borrow_mut() = Some(Handlers::new(&settings, vec![id]));
    }

    fn watch_files(&self) {
        let mut files: Vec<PathBuf> =
            self.sheets.borrow_mut().all().flat_map(|s| s.files().iter().cloned()).collect();
        files.sort();
        files.dedup();
        if let Some(watch) = &*self.watch.borrow() {
            watch.watch(files);
        }
    }

    fn report_errors(&self) {
        let errors: Vec<String> =
            self.sheets.borrow_mut().all().flat_map(|s| s.errors.clone()).collect();
        if *self.reported.borrow() != errors {
            (self.on_errors)(&errors);
            *self.reported.borrow_mut() = errors;
        }
    }
}

// Reloads each stylesheet that depends on one of `paths`, then watches what they import now.
fn reload(weak: &Weak<Inner>, paths: &[PathBuf]) {
    let Some(inner) = weak.upgrade() else { return };
    for sheet in inner.sheets.borrow_mut().all() {
        if sheet.files().iter().any(|f| paths.contains(f)) {
            sheet.load(&inner.display, &inner.config_dir);
        }
    }
    inner.watch_files();
    inner.report_errors();
}

impl Drop for Styles {
    fn drop(&mut self) {
        self.inner.scheme_handler.borrow_mut().take();
        for sheet in self.inner.sheets.borrow_mut().all() {
            sheet.unload(&self.inner.display);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::temp_dir;

    #[test]
    fn user_themes_come_before_built_in_ones() {
        let dir = temp_dir();
        assert_eq!(
            theme_source(dir.path(), "default"),
            Some(Source::BuiltIn("data/themes/default/theme.css"))
        );
        assert_eq!(theme_source(dir.path(), "nope"), None);
        let user = dir.path().join("themes/default/theme.css");
        std::fs::create_dir_all(user.parent().unwrap()).unwrap();
        std::fs::write(&user, "").unwrap();
        assert_eq!(theme_source(dir.path(), "default"), Some(Source::File(user)));
    }
}
