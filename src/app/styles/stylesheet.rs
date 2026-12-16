// One CSS source in a GTK provider of its own, reloaded atomically: a reload that doesn't parse
// keeps the previous provider.
use std::cell::RefCell;
use std::path::{Path, PathBuf};
use std::rc::Rc;

use gtk::gdk;
use gtk::prelude::*;

use super::imports::import_closure;

/// Where a stylesheet comes from.
#[derive(Clone, Debug, PartialEq)]
pub(super) enum Source {
    /// A file in the binary, by its embedded name.
    BuiltIn(&'static str),
    File(PathBuf),
}

/// A parse error: the file it's in (when GTK knows), its line counting from 1, and the message.
type ParseError = (Option<PathBuf>, usize, String);

/// One CSS source in a provider of its own. Each load parses into a new provider, which replaces
/// the old one only if it parsed; the first load applies even with errors, as there is nothing to
/// keep. Errors are logged at their file and line.
pub(super) struct Stylesheet {
    pub(super) source: Source,
    priority: u32,
    /// A missing file applies nothing until it's created (`style.css`).
    optional: bool,
    pub(super) provider: Option<gtk::CssProvider>,
    /// The last load's errors, as `file:line: message`.
    pub(super) errors: Vec<String>,
}

impl Stylesheet {
    pub(super) fn new(source: Source, priority: u32, optional: bool) -> Self {
        Self { source, priority, optional, provider: None, errors: Vec::new() }
    }

    pub(super) fn load(&mut self, display: &gdk::Display, root: &Path) {
        if self.is_missing() {
            return self.unload(display);
        }
        let (next, errors) = self.parse();
        self.log_errors(&errors, root);
        if errors.is_empty() || self.provider.is_none() {
            self.unload(display);
            gtk::style_context_add_provider_for_display(display, &next, self.priority);
            self.provider = Some(next);
        } else {
            let message =
                format!("{}: keeping the previous styles until it parses", self.name(root));
            crate::log::console(log::Level::Warn, "config", None, None, 0, &message);
        }
        // After `unload`, which clears them: a first load applies even with errors.
        self.errors = self.located(&errors, root);
    }

    pub(super) fn unload(&mut self, display: &gdk::Display) {
        self.errors.clear();
        if let Some(provider) = self.provider.take() {
            gtk::style_context_remove_provider_for_display(display, &provider);
        }
    }

    /// Every file whose change should reload this one: itself and what it imports.
    pub(super) fn files(&self) -> Vec<PathBuf> {
        match &self.source {
            Source::BuiltIn(_) => Vec::new(),
            Source::File(path) => import_closure(path),
        }
    }

    fn is_missing(&self) -> bool {
        matches!(&self.source, Source::File(path) if self.optional && !path.exists())
    }

    /// A new provider with the source parsed into it, and the errors on the way.
    fn parse(&self) -> (gtk::CssProvider, Vec<ParseError>) {
        let next = gtk::CssProvider::new();
        apply_color_scheme(&next);
        let errors = Rc::new(RefCell::new(Vec::new()));
        let sink = errors.clone();
        let id = next.connect_parsing_error(move |_, section, error| {
            let file = section.file().and_then(|f| f.path());
            // GTK counts lines from 0.
            let line = section.start_location().lines() + 1;
            sink.borrow_mut().push((file, line, error.message().to_owned()));
        });
        match &self.source {
            Source::BuiltIn(name) => {
                next.load_from_string(crate::embedded_file(name).map_or("", |(_, text)| text))
            }
            Source::File(path) => next.load_from_path(path),
        }
        next.disconnect(id);
        (next, errors.take())
    }

    fn log_errors(&self, errors: &[ParseError], root: &Path) {
        for (file, line, message) in errors {
            let shown = self.file_name(file.as_deref(), root);
            let line = u32::try_from(*line).unwrap_or(0);
            crate::log::console(log::Level::Error, "config", None, Some(&shown), line, message);
        }
    }

    fn located(&self, errors: &[ParseError], root: &Path) -> Vec<String> {
        let locate = |(file, line, message): &ParseError| {
            format!("{}:{line}: {message}", self.file_name(file.as_deref(), root))
        };
        errors.iter().map(locate).collect()
    }

    // The file an error is in, as shown: where GTK says, else this sheet's.
    fn file_name(&self, file: Option<&Path>, root: &Path) -> String {
        file.map(|f| shown_path(f, root)).unwrap_or_else(|| self.name(root))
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
pub(super) fn apply_color_scheme(provider: &gtk::CssProvider) {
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

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::{TempDir, on_main_context, temp_dir};

    const SHIPPED: &[&str] = &[
        "data/style/base.css",
        "data/themes/default/theme.css",
        "data/themes/islands/theme.css",
        "data/themes/islands-leaf/theme.css",
        "data/themes/leaves/theme.css",
    ];

    // GTK parses CSS only once initialized, which needs a display: without one (the plain
    // `cargo test` job) this passes without parsing; CI's smoke job runs it in headless Sway.
    #[test]
    fn styles_shipped_stylesheets_parse_without_errors() {
        let errors = on_main_context(|| {
            if gtk::init().is_err() {
                return Vec::new();
            }
            let manifest = Path::new(env!("CARGO_MANIFEST_DIR"));
            let dir = temp_dir();
            let colors = rendered_matugen(&manifest.join("data/init/matugen/colors.css"), &dir);
            let init = [Source::File(manifest.join("data/init/style.css")), Source::File(colors)];
            let sources = SHIPPED.iter().map(|name| Source::BuiltIn(name)).chain(init);
            sources.flat_map(|source| errors_in(source, manifest)).collect::<Vec<_>>()
        });
        assert_eq!(errors, Vec::<String>::new());
    }

    fn errors_in(source: Source, root: &Path) -> Vec<String> {
        let sheet = Stylesheet::new(source, 0, false);
        let (_, errors) = sheet.parse();
        sheet.located(&errors, root)
    }

    /// The matugen template as matugen renders it, a colour in each placeholder, in `dir`.
    fn rendered_matugen(template: &Path, dir: &TempDir) -> PathBuf {
        let text = std::fs::read_to_string(template).unwrap();
        let out = dir.path().join("colors.css");
        std::fs::write(&out, placeholders_filled(&text)).unwrap();
        out
    }

    fn placeholders_filled(text: &str) -> String {
        let mut out = String::new();
        let mut rest = text;
        while let Some((before, after)) = rest.split_once("{{") {
            out.push_str(before);
            out.push_str("#808080");
            rest = after.split_once("}}").map_or("", |(_, tail)| tail);
        }
        out + rest
    }
}
