// Lunebar's CSS on the display (theming.md, "What sits under Lunebar's CSS"), lowest first: the base
// stylesheet, the default theme's palette, the theme, and the config folder's `style.css`, each in a
// provider of its own above gtk.css, all following the system's colour scheme. A file changing, or
// one it imports, reloads it in place; a new theme swaps the theme's provider.
use std::cell::RefCell;
use std::path::{Path, PathBuf};
use std::rc::{Rc, Weak};

use gtk::prelude::*;
use gtk::{gdk, glib};

use crate::host::files::FileWatch;

const USER: u32 = gtk::STYLE_PROVIDER_PRIORITY_USER;
const BASE: (&str, u32) = ("data/style/base.css", USER + 1);
const PALETTE: (&str, u32) = ("data/themes/default/theme.css", USER + 2);
const THEME_PRIORITY: u32 = USER + 3;
const USER_PRIORITY: u32 = USER + 4;

/// Where a stylesheet comes from.
#[derive(Clone, Debug, PartialEq)]
enum Source {
    /// A file in the binary, by its embedded name.
    BuiltIn(&'static str),
    File(PathBuf),
}

/// One CSS source in a provider of its own. Each load parses into a new provider, which replaces
/// the old one only if it parsed; the first load applies even with errors, as there is nothing to
/// keep. Errors are logged at their file and line.
struct Stylesheet {
    source: Source,
    priority: u32,
    /// A missing file applies nothing until it's created (`style.css`).
    optional: bool,
    provider: Option<gtk::CssProvider>,
}

impl Stylesheet {
    fn new(source: Source, priority: u32, optional: bool) -> Self {
        Self { source, priority, optional, provider: None }
    }

    fn load(&mut self, display: &gdk::Display, root: &Path) {
        if let Source::File(path) = &self.source
            && self.optional
            && !path.exists()
        {
            return self.unload(display);
        }
        let next = gtk::CssProvider::new();
        apply_color_scheme(&next);
        let errors = Rc::new(RefCell::new(Vec::new()));
        let sink = errors.clone();
        let id = next.connect_parsing_error(move |_, section, error| {
            let file = section.file().and_then(|f| f.path());
            // GTK counts lines from 0.
            sink.borrow_mut().push((
                file,
                section.start_location().lines() + 1,
                error.message().to_owned(),
            ));
        });
        match &self.source {
            Source::BuiltIn(name) => {
                next.load_from_string(crate::embedded_file(name).unwrap_or_default())
            }
            Source::File(path) => next.load_from_path(path),
        }
        next.disconnect(id);
        let errors = errors.take();
        for (file, line, message) in &errors {
            let shown =
                file.as_deref().map(|f| shown_path(f, root)).unwrap_or_else(|| self.name(root));
            crate::log::console(
                log::Level::Error,
                "config",
                None,
                Some(&shown),
                u32::try_from(*line).unwrap_or(0),
                message,
            );
        }
        if errors.is_empty() || self.provider.is_none() {
            self.unload(display);
            gtk::style_context_add_provider_for_display(display, &next, self.priority);
            self.provider = Some(next);
        } else {
            let message =
                format!("{}: keeping the previous styles until it parses", self.name(root));
            crate::log::console(log::Level::Warn, "config", None, None, 0, &message);
        }
    }

    fn unload(&mut self, display: &gdk::Display) {
        if let Some(provider) = self.provider.take() {
            gtk::style_context_remove_provider_for_display(display, &provider);
        }
    }

    /// Every file whose change should reload this one: itself and what it imports.
    fn files(&self) -> Vec<PathBuf> {
        match &self.source {
            Source::BuiltIn(_) => Vec::new(),
            Source::File(path) => import_closure(path),
        }
    }

    fn name(&self, root: &Path) -> String {
        match &self.source {
            Source::BuiltIn(name) => format!("builtin/{name}"),
            Source::File(path) => shown_path(path, root),
        }
    }
}

// GTK applies the system colour scheme only to its own providers; `Styles` reapplies it when the
// setting changes.
fn apply_color_scheme(provider: &gtk::CssProvider) {
    if let Some(settings) = gtk::Settings::default() {
        provider.set_property_from_value(
            "prefers-color-scheme",
            &settings.property_value("gtk-interface-color-scheme"),
        );
    }
}

/// `path` relative to `root` when it's inside it (`widgets.css`), else as it is.
fn shown_path(path: &Path, root: &Path) -> String {
    path.strip_prefix(root).unwrap_or(path).to_string_lossy().into_owned()
}

/// The stylesheets on the display, reloaded as their files change.
pub struct Styles {
    inner: Rc<Inner>,
}

struct Inner {
    display: gdk::Display,
    config_dir: PathBuf,
    sheets: RefCell<Sheets>,
    watch: RefCell<Option<FileWatch>>,
    scheme_handler: RefCell<Option<(gtk::Settings, glib::SignalHandlerId)>>,
}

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
    pub fn new(display: &gdk::Display, config_dir: &Path) -> Self {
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
        });
        let weak = Rc::downgrade(&inner);
        *inner.watch.borrow_mut() = Some(FileWatch::new(move |paths| reload(&weak, &paths)));
        inner.follow_color_scheme();
        for sheet in inner.sheets.borrow_mut().all() {
            sheet.load(display, config_dir);
        }
        inner.watch_files();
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
        return crate::log::console(log::Level::Error, "config", None, None, 0, &message);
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
    let built_in = format!("data/themes/{name}/theme.css");
    crate::embedded::FILES
        .iter()
        .find(|(path, _)| *path == built_in)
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
        *self.scheme_handler.borrow_mut() = Some((settings, id));
    }

    fn watch_files(&self) {
        let mut files: Vec<PathBuf> =
            self.sheets.borrow_mut().all().flat_map(|s| s.files()).collect();
        files.sort();
        files.dedup();
        if let Some(watch) = &*self.watch.borrow() {
            watch.watch(files);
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
}

impl Drop for Styles {
    fn drop(&mut self) {
        if let Some((settings, id)) = self.inner.scheme_handler.borrow_mut().take() {
            settings.disconnect(id);
        }
        for sheet in self.inner.sheets.borrow_mut().all() {
            sheet.unload(&self.inner.display);
        }
    }
}

/// The targets of `css`'s `@import` rules as written: `@import "a.css";`, `url(a.css)`,
/// `url('a.css')`. Rules inside comments don't count.
pub fn import_targets(css: &str) -> Vec<String> {
    let text = strip_comments(css);
    let mut found = Vec::new();
    let mut rest = text.as_str();
    while let Some(at) = rest.find("@import") {
        rest = rest[at + "@import".len()..].trim_start();
        let inner = rest.strip_prefix("url(").map_or(rest, str::trim_start);
        let target = match inner.chars().next() {
            Some(q @ ('"' | '\'')) => inner[1..].split(q).next(),
            _ => inner
                .split(|c: char| c.is_whitespace() || matches!(c, '"' | '\'' | ')' | ';'))
                .next(),
        };
        if let Some(t) = target.filter(|t| !t.is_empty()) {
            found.push(t.to_owned());
        }
    }
    found
}

fn strip_comments(css: &str) -> String {
    let mut out = String::with_capacity(css.len());
    let mut rest = css;
    while let Some(start) = rest.find("/*") {
        out.push_str(&rest[..start]);
        rest = rest[start + 2..].find("*/").map_or("", |end| &rest[start + 2 + end + 2..]);
    }
    out.push_str(rest);
    out
}

/// `path` and every local file it imports, directly or through others, each once; files that can't
/// be read are included (creating one should reload), not followed.
pub fn import_closure(path: &Path) -> Vec<PathBuf> {
    let mut files = Vec::new();
    add_with_imports(path, &mut files);
    files
}

fn add_with_imports(path: &Path, files: &mut Vec<PathBuf>) {
    if files.iter().any(|f| f == path) {
        return;
    }
    files.push(path.to_owned());
    let Ok(text) = std::fs::read_to_string(path) else { return };
    let folder = path.parent().unwrap_or(Path::new("/"));
    for target in import_targets(&text) {
        if !target.contains("://") {
            let resolved = crate::engine::normalize(&folder.join(target).to_string_lossy());
            add_with_imports(Path::new(&resolved), files);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::TempDir;

    #[test]
    fn import_forms_and_comments() {
        let css = r#"@import "a.css"; @import url(b.css); @import url( 'c.css' );
            /* @import "hidden.css"; */ @import 'd.css' screen;"#;
        assert_eq!(import_targets(css), ["a.css", "b.css", "c.css", "d.css"]);
        assert!(import_targets("/* unterminated @import 'x.css';").is_empty());
    }

    #[test]
    fn the_closure_follows_local_imports_once() {
        let dir = TempDir::new();
        let p = |n: &str| dir.path().join(n);
        std::fs::create_dir(p("sub")).unwrap();
        std::fs::write(
            p("theme.css"),
            r#"@import "sub/size.css"; @import "missing.css"; @import url(https://x/y.css);"#,
        )
        .unwrap();
        std::fs::write(p("sub/size.css"), r#"@import "../theme.css";"#).unwrap();
        assert_eq!(
            import_closure(&p("theme.css")),
            [p("theme.css"), p("sub/size.css"), p("missing.css")]
        );
    }

    #[test]
    fn user_themes_come_before_built_in_ones() {
        let dir = TempDir::new();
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
