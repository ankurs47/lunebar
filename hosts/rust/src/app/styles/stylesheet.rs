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
pub enum Source {
    /// A file in the binary, by its embedded name.
    BuiltIn(&'static str),
    File(PathBuf),
}

/// A parse error: the file it's in (when GTK knows), its line counting from 1, and the message.
type ParseError = (Option<PathBuf>, usize, String);

/// One CSS source in a provider of its own. Each load parses into a new provider, which replaces
/// the old one only if it parsed; the first load applies even with errors, as there is nothing to
/// keep. Errors are logged at their file and line.
pub struct Stylesheet {
    pub(super) source: Source,
    priority: u32,
    /// A missing file applies nothing until it's created (`style.css`).
    optional: bool,
    pub(super) provider: Option<gtk::CssProvider>,
    /// The last load's errors, as `file:line: message`.
    pub errors: Vec<String>,
    /// What the last load read: the file and what it imports.
    files: Vec<PathBuf>,
}

impl Stylesheet {
    pub fn new(source: Source, priority: u32, optional: bool) -> Self {
        Self { source, priority, optional, provider: None, errors: Vec::new(), files: Vec::new() }
    }

    pub fn load(&mut self, display: &gdk::Display, root: &Path) {
        self.files = match &self.source {
            Source::BuiltIn(_) => Vec::new(),
            Source::File(path) => import_closure(path),
        };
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
            crate::platform::log::console(log::Level::Warn, "config", None, None, 0, &message);
        }
        // After `unload`, which clears them: a first load applies even with errors.
        self.errors = self.located(&errors, root);
    }

    pub fn unload(&mut self, display: &gdk::Display) {
        self.errors.clear();
        if let Some(provider) = self.provider.take() {
            gtk::style_context_remove_provider_for_display(display, &provider);
        }
    }

    /// Every file whose change should reload this one: itself and what it imports, as of the
    /// last load.
    pub fn files(&self) -> &[PathBuf] {
        &self.files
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
            crate::platform::log::console(
                log::Level::Error,
                "config",
                None,
                Some(&shown),
                line,
                message,
            );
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
    // What needs GTK on a display is in tests/styles.rs.

    const MATUGEN: &str = "data/init/matugen/colors.css";

    // A filled control reads its text from --on-<tone>, so every tone the palette sets needs one.
    #[test]
    fn styles_matugen_sets_a_foreground_for_each_tone_it_sets() {
        let (_, text) = crate::embedded_file(MATUGEN).expect("matugen template is embedded");
        let declares = |name: &str| text.contains(&format!("--{name}:"));
        let tones = ["accent", "info", "success", "warning", "danger"];
        let set: Vec<_> = tones.into_iter().filter(|t| declares(t)).collect();
        assert!(!set.is_empty(), "the template sets no tone");
        let missing = set.into_iter().filter(|t| !declares(&format!("on-{t}")));
        assert_eq!(missing.collect::<Vec<_>>(), Vec::<&str>::new());
    }

    #[test]
    fn styles_base_css_reads_no_undefined_radius() {
        let (_, text) = crate::embedded_file("data/style/base.css").expect("base.css is embedded");
        assert!(!text.contains("--radius-md"), "no theme defines --radius-md");
    }
}
