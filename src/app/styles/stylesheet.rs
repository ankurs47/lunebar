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

    const MATUGEN: &str = "data/init/matugen/colors.css";

    /// Runs `test` with GTK initialized, or skips it (`None`) where there is no display at all,
    /// as in the plain `cargo test` job; CI's smoke job runs these in headless Sway. With a
    /// display, GTK failing to initialize is a failure, not a skip.
    fn with_gtk<R: Send + 'static>(test: impl FnOnce() -> R + Send + 'static) -> Option<R> {
        let display = ["WAYLAND_DISPLAY", "DISPLAY"].iter().any(|v| std::env::var_os(v).is_some());
        display.then(|| {
            on_main_context(move || {
                gtk::init().expect("GTK initializes on the display");
                test()
            })
        })
    }

    #[test]
    fn styles_every_embedded_stylesheet_parses_without_errors() {
        let checked = with_gtk(|| {
            let dir = temp_dir();
            let css = crate::embedded::FILES.iter().filter(|(name, _)| name.ends_with(".css"));
            let names = css.clone().map(|(name, _)| *name).collect::<Vec<_>>();
            let errors = css.flat_map(|(name, text)| errors_in(source_of(name, text, &dir), &dir));
            (names, errors.collect::<Vec<_>>())
        });
        let Some((names, errors)) = checked else { return };
        assert!(names.contains(&"data/style/base.css") && names.contains(&MATUGEN), "{names:?}");
        assert_eq!(errors, Vec::<String>::new());
    }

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

    // A label's or chip's own tone colours its text, but a filled variant, `selected` and
    // `armed` still set it: the toned rules are more specific than the plain vocabulary.
    #[test]
    fn styles_a_tone_yields_to_filled_selected_and_armed() {
        let colors = with_gtk(|| {
            let sheets = shipped_on_display();
            let label = |classes: &[&str]| fg(gtk::Label::new(None), classes);
            let chip = |classes: &[&str]| fg(gtk::Box::default(), classes);
            let colors = [
                [
                    label(&["toned", "tone-danger", "variant-filled"]),
                    label(&["toned", "tone-danger"]),
                ],
                [
                    chip(&["chip", "toned", "tone-danger", "variant-filled"]),
                    label(&["toned", "tone-danger"]),
                ],
                [label(&["toned", "tone-info", "selected"]), label(&["selected"])],
                [label(&["toned", "tone-info", "armed"]), label(&["armed"])],
                // A w.item's state paints its row, not its whole column.
                [chip(&["item", "toned", "tone-info", "selected"]), chip(&["item"])],
                [chip(&["item", "toned", "tone-info", "armed"]), chip(&["item"])],
            ];
            drop(sheets);
            colors
        });
        let Some([filled, chip, selected, armed, item_selected, item_armed]) = colors else {
            return;
        };
        assert_eq!(item_selected[0], item_selected[1], "a selected item's column keeps its colour");
        assert_eq!(item_armed[0], item_armed[1], "an armed item's column keeps its colour");
        assert_ne!(filled[0], filled[1], "a filled label's text is not its background");
        assert_ne!(chip[0], chip[1], "a filled chip's text is not its background");
        assert_eq!(selected[0], selected[1], "selected wins over a tone");
        assert_eq!(armed[0], armed[1], "armed wins over a tone");
    }

    // Emphasis is loudness on top of the colour: a muted danger label or tinted button is a muted
    // red or accent, not the gray an untoned one takes.
    #[test]
    fn styles_emphasis_keeps_a_tone_or_variant_colour() {
        let colors = with_gtk(|| {
            let sheets = shipped_on_display();
            let label = |classes: &[&str]| fg(gtk::Label::new(None), classes);
            let button = |classes: &[&str]| fg(gtk::Button::new(), classes);
            let colors = [
                label(&["emphasis-muted"]),
                label(&["toned", "tone-danger", "emphasis-muted"]),
                button(&["variant-tinted", "emphasis-muted"]),
                button(&["variant-ghost", "toned", "tone-danger", "emphasis-muted"]),
            ];
            drop(sheets);
            colors
        });
        let Some([grey, toned, tinted, ghost]) = colors else { return };
        assert_ne!(toned, grey, "a muted danger label is not grey");
        assert_ne!(tinted, grey, "a muted tinted button is not grey");
        assert_eq!(ghost, toned, "a muted danger ghost is the muted danger");
    }

    // `size` pads a surface (a weather tile) but not a button or chip inside a sized widget.
    #[test]
    fn styles_a_size_pads_its_own_surface_not_the_controls_inside() {
        let widths = with_gtk(|| {
            let sheets = shipped_on_display();
            let width = |w: &gtk::Widget| w.measure(gtk::Orientation::Horizontal, -1).0;
            let tile = gtk::Box::default();
            ["surface-panel", "size-sm"].iter().for_each(|c| tile.add_css_class(c));
            let row = gtk::Box::default();
            row.add_css_class("size-md");
            let inner = gtk::Button::new();
            row.append(&inner);
            // The tray: an unsized strip on a panel surface, a module on the bar.
            let tray = gtk::Box::default();
            ["module", "surface-panel"].iter().for_each(|c| tray.add_css_class(c));
            let module = gtk::Box::default();
            module.add_css_class("module");
            let widgets: [gtk::Widget; 4] =
                [tile.upcast(), inner.upcast(), tray.upcast(), module.upcast()];
            let widths = widgets.map(|w| width(&w));
            drop(sheets);
            widths
        });
        let Some([tile, inner, tray, module]) = widths else { return };
        assert!(tile > 0, "a sized surface is padded");
        assert_eq!(inner, 0, "an unsized button in a sized row is not");
        assert!(module > 0, "a module has its own padding");
        assert_eq!(tray, module, "an unsized surface keeps a module's padding");
    }

    // Selected, a toned tinted label keeps its tone's text, as a filled one keeps --on-tone.
    #[test]
    fn styles_a_tinted_variant_keeps_its_tone_when_selected() {
        let colors = with_gtk(|| {
            let sheets = shipped_on_display();
            let label = |classes: &[&str]| fg(gtk::Label::new(None), classes);
            let colors = [
                label(&["toned", "tone-danger", "variant-tinted", "selected"]),
                label(&["toned", "tone-danger", "variant-tinted"]),
            ];
            drop(sheets);
            colors
        });
        let Some([selected, rest]) = colors else { return };
        assert_eq!(selected, rest);
    }

    // An untoned message keeps the panel's border on all four sides; only a toned one draws the
    // accent at its start.
    #[test]
    fn styles_an_untoned_message_keeps_the_panel_border() {
        let widths = with_gtk(|| {
            let sheets = shipped_on_display();
            let width = |classes: &[&str]| {
                let message = gtk::Box::default();
                classes.iter().for_each(|c| message.add_css_class(c));
                message.measure(gtk::Orientation::Horizontal, -1).0
            };
            let toned = ["message", "toned", "tone-danger"];
            let plain = [width(&["message"]), width(&toned)];
            let theme = css_on_display(":root { --panel-border: 3px solid red; }");
            let bordered = [width(&["message"]), width(&toned)];
            drop((theme, sheets));
            (plain, bordered)
        });
        let Some(([plain, toned], [bordered, toned_bordered])) = widths else { return };
        assert_eq!(bordered - plain, 6, "the panel border on both sides");
        assert_eq!(toned - plain, 1, "a toned message draws the accent at its start");
        assert_eq!(toned_bordered - plain, 4, "the accent replaces the panel border's start");
    }

    // An unread counter takes the accent, but an untoned variant or state on it still sets the
    // colour: a filled one keeps its --on-tone text, not accent on accent.
    #[test]
    fn styles_an_unread_counter_yields_to_variants_and_states() {
        let colors = with_gtk(|| {
            let sheets = shipped_on_display();
            let counter = |classes: &[&str]| fg(gtk::Box::default(), classes);
            let colors = [
                [counter(&["counter", "unread", "variant-filled"]), counter(&["variant-filled"])],
                [counter(&["counter", "unread", "selected"]), counter(&["selected"])],
                [counter(&["counter", "unread", "armed"]), counter(&["armed"])],
                [counter(&["counter", "unread"]), counter(&["counter"])],
                // w.notifications has `.unread` too, and keeps the module's colour.
                [counter(&["notifications", "module", "unread"]), counter(&["module"])],
                // Read, a counter keeps the colours of what it is: a module, a state.
                [counter(&["counter", "module"]), counter(&["module"])],
                [counter(&["counter", "muted"]), counter(&["muted"])],
                [
                    counter(&["counter", "unread", "emphasis-muted"]),
                    counter(&["counter", "unread"]),
                ],
            ];
            drop(sheets);
            colors
        });
        let Some([filled, selected, armed, unread, notifications, module, muted, emphasis]) =
            colors
        else {
            return;
        };
        assert_eq!(module[0], module[1], "a read counter module keeps --module-fg");
        assert_eq!(muted[0], muted[1], "a read counter keeps its state's colour");
        assert_ne!(emphasis[0], emphasis[1], "emphasis applies to an unread counter");
        assert_eq!(notifications[0], notifications[1], "unread is the counter's alone");
        assert_eq!(filled[0], filled[1], "filled wins over unread");
        assert_eq!(selected[0], selected[1], "selected wins over unread");
        assert_eq!(armed[0], armed[1], "armed wins over unread");
        assert_ne!(unread[0], unread[1], "unread takes the accent");
    }

    #[test]
    fn styles_base_css_reads_no_undefined_radius() {
        let (_, text) = crate::embedded_file("data/style/base.css").expect("base.css is embedded");
        assert!(!text.contains("--radius-md"), "no theme defines --radius-md");
    }

    /// `css` on the display, above the shipped sheets, while the guard lives.
    fn css_on_display(css: &str) -> impl Drop {
        struct Loaded(gdk::Display, gtk::CssProvider);
        impl Drop for Loaded {
            fn drop(&mut self) {
                gtk::style_context_remove_provider_for_display(&self.0, &self.1);
            }
        }
        let display = gdk::Display::default().expect("a display once GTK initialized");
        let provider = gtk::CssProvider::new();
        provider.load_from_string(css);
        gtk::style_context_add_provider_for_display(&display, &provider, USER + 10);
        Loaded(display, provider)
    }

    /// base.css and the default palette on the display while the guard lives.
    fn shipped_on_display() -> impl Drop {
        struct Loaded(gdk::Display, Vec<Stylesheet>);
        impl Drop for Loaded {
            fn drop(&mut self) {
                self.1.iter_mut().for_each(|s| s.unload(&self.0));
            }
        }
        let display = gdk::Display::default().expect("a display once GTK initialized");
        let sheets = ["data/style/base.css", "data/themes/default/theme.css"];
        let loaded = sheets.iter().zip(1..).map(|(name, above)| {
            let mut sheet = Stylesheet::new(Source::BuiltIn(name), USER + above, false);
            sheet.load(&display, Path::new(""));
            sheet
        });
        Loaded(display.clone(), loaded.collect())
    }

    const USER: u32 = gtk::STYLE_PROVIDER_PRIORITY_USER;

    fn fg(widget: impl IsA<gtk::Widget>, classes: &[&str]) -> String {
        classes.iter().for_each(|c| widget.add_css_class(c));
        widget.color().to_string()
    }

    fn errors_in(source: Source, root: &TempDir) -> Vec<String> {
        let sheet = Stylesheet::new(source, 0, false);
        let (_, errors) = sheet.parse();
        sheet.located(&errors, root.path())
    }

    /// An embedded stylesheet; matugen's template as matugen renders it, in `dir`.
    fn source_of(name: &'static str, text: &str, dir: &TempDir) -> Source {
        if name != MATUGEN {
            return Source::BuiltIn(name);
        }
        let out = dir.path().join("colors.css");
        std::fs::write(&out, placeholders_filled(text)).unwrap();
        Source::File(out)
    }

    /// A colour in each `{{…}}`; an unclosed one is left for the parser to report.
    fn placeholders_filled(text: &str) -> String {
        let mut out = String::new();
        let mut rest = text;
        while let Some((before, after)) = rest.split_once("{{") {
            let Some((_, tail)) = after.split_once("}}") else { break };
            out.push_str(before);
            out.push_str("#808080");
            rest = tail;
        }
        out + rest
    }
}
