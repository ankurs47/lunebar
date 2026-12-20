// The shipped CSS on a real GTK display: it parses, and its rules resolve as the vocabulary says.
// An integration test so that it links the library a release build already has instead of
// compiling it again under cfg(test) (#335). GTK wants one thread, so this runs its checks in turn
// on the main one (`harness = false`). Without a display it skips, as in the plain `cargo test`
// job; CI's smoke job runs it in headless Sway: `tools/bench/run.sh cargo test --test styles`.
// It holds every check that needs a display and the library, glyph layouts included.
use std::path::Path;

use gtk::gdk;
use gtk::prelude::*;
use lunebar::app::styles::stylesheet::{Source, Stylesheet};
use lunebar::icons::glyph::Glyph;

const MATUGEN: &str = "data/init/matugen/colors.css";
const USER: u32 = gtk::STYLE_PROVIDER_PRIORITY_USER;

const CHECKS: &[(&str, fn())] = &[
    ("every_embedded_stylesheet_parses_without_errors", every_embedded_stylesheet_parses),
    ("a_tone_yields_to_filled_selected_and_armed", a_tone_yields_to_filled_selected_and_armed),
    ("emphasis_keeps_a_tone_or_variant_colour", emphasis_keeps_a_tone_or_variant_colour),
    ("a_size_pads_its_own_surface_not_the_controls_inside", a_size_pads_its_own_surface),
    ("a_tinted_variant_keeps_its_tone_when_selected", a_tinted_variant_keeps_its_tone),
    ("an_untoned_message_keeps_the_panel_border", an_untoned_message_keeps_the_panel_border),
    ("an_unread_counter_yields_to_variants_and_states", an_unread_counter_yields),
    ("files_follow_the_last_load", files_follow_the_last_load),
    (
        "a_missing_sheet_still_lists_its_file_and_new_imports_follow",
        a_missing_sheet_still_lists_its_file_and_new_imports_follow,
    ),
    (
        "a_glyph_is_shaped_again_only_when_its_box_or_context_changes",
        a_glyph_is_shaped_again_only_when_its_box_or_context_changes,
    ),
];

fn main() {
    lunebar::headless::require();
    let display = ["WAYLAND_DISPLAY", "DISPLAY"].iter().any(|v| std::env::var_os(v).is_some());
    if !display {
        eprintln!("styles: skipped (no display)");
        return;
    }
    // With a display, GTK failing to initialize is a failure, not a skip.
    gtk::init().expect("GTK initializes on the display");
    let filter = std::env::args().nth(1).filter(|a| !a.starts_with('-'));
    for (name, check) in CHECKS {
        if filter.as_deref().is_none_or(|f| name.contains(f)) {
            check();
            println!("test {name} ... ok");
        }
    }
}

fn every_embedded_stylesheet_parses() {
    let dir = tempfile::tempdir().expect("a temp folder");
    let css = lunebar::embedded::FILES.iter().filter(|(name, _)| name.ends_with(".css"));
    let names = css.clone().map(|(name, _)| *name).collect::<Vec<_>>();
    assert!(names.contains(&"data/style/base.css") && names.contains(&MATUGEN), "{names:?}");
    let errors =
        css.flat_map(|(name, text)| errors_in(source_of(name, text, dir.path()), dir.path()));
    assert_eq!(errors.collect::<Vec<_>>(), Vec::<String>::new());
}

// A label's or chip's own tone colours its text, but a filled variant, `selected` and `armed`
// still set it: the toned rules are more specific than the plain vocabulary.
fn a_tone_yields_to_filled_selected_and_armed() {
    let sheets = shipped_on_display();
    let label = |classes: &[&str]| fg(gtk::Label::new(None), classes);
    let chip = |classes: &[&str]| fg(gtk::Box::default(), classes);
    let filled =
        [label(&["toned", "tone-danger", "variant-filled"]), label(&["toned", "tone-danger"])];
    let filled_chip = [
        chip(&["chip", "toned", "tone-danger", "variant-filled"]),
        label(&["toned", "tone-danger"]),
    ];
    let selected = [label(&["toned", "tone-info", "selected"]), label(&["selected"])];
    let armed = [label(&["toned", "tone-info", "armed"]), label(&["armed"])];
    // A w.item's state paints its row, not its whole column.
    let item_selected = [chip(&["item", "toned", "tone-info", "selected"]), chip(&["item"])];
    let item_armed = [chip(&["item", "toned", "tone-info", "armed"]), chip(&["item"])];
    drop(sheets);
    assert_eq!(item_selected[0], item_selected[1], "a selected item's column keeps its colour");
    assert_eq!(item_armed[0], item_armed[1], "an armed item's column keeps its colour");
    assert_ne!(filled[0], filled[1], "a filled label's text is not its background");
    assert_ne!(filled_chip[0], filled_chip[1], "a filled chip's text is not its background");
    assert_eq!(selected[0], selected[1], "selected wins over a tone");
    assert_eq!(armed[0], armed[1], "armed wins over a tone");
}

// Emphasis is loudness on top of the colour: a muted danger label or tinted button is a muted red
// or accent, not the gray an untoned one takes.
fn emphasis_keeps_a_tone_or_variant_colour() {
    let sheets = shipped_on_display();
    let label = |classes: &[&str]| fg(gtk::Label::new(None), classes);
    let button = |classes: &[&str]| fg(gtk::Button::new(), classes);
    let grey = label(&["emphasis-muted"]);
    let toned = label(&["toned", "tone-danger", "emphasis-muted"]);
    let tinted = button(&["variant-tinted", "emphasis-muted"]);
    let ghost = button(&["variant-ghost", "toned", "tone-danger", "emphasis-muted"]);
    drop(sheets);
    assert_ne!(toned, grey, "a muted danger label is not grey");
    assert_ne!(tinted, grey, "a muted tinted button is not grey");
    assert_eq!(ghost, toned, "a muted danger ghost is the muted danger");
}

// `size` pads a surface (a weather tile) but not a button or chip inside a sized widget.
fn a_size_pads_its_own_surface() {
    let sheets = shipped_on_display();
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
    let widgets: [gtk::Widget; 4] = [tile.upcast(), inner.upcast(), tray.upcast(), module.upcast()];
    let [tile, inner, tray, module] =
        widgets.map(|w| w.measure(gtk::Orientation::Horizontal, -1).0);
    drop(sheets);
    assert!(tile > 0, "a sized surface is padded");
    assert_eq!(inner, 0, "an unsized button in a sized row is not");
    assert!(module > 0, "a module has its own padding");
    assert_eq!(tray, module, "an unsized surface keeps a module's padding");
}

// Selected, a toned tinted label keeps its tone's text, as a filled one keeps --on-tone.
fn a_tinted_variant_keeps_its_tone() {
    let sheets = shipped_on_display();
    let label = |classes: &[&str]| fg(gtk::Label::new(None), classes);
    let selected = label(&["toned", "tone-danger", "variant-tinted", "selected"]);
    let rest = label(&["toned", "tone-danger", "variant-tinted"]);
    drop(sheets);
    assert_eq!(selected, rest);
}

// An untoned message keeps the panel's border on all four sides; only a toned one draws the
// accent at its start.
fn an_untoned_message_keeps_the_panel_border() {
    let sheets = shipped_on_display();
    let width = |classes: &[&str]| {
        let message = gtk::Box::default();
        classes.iter().for_each(|c| message.add_css_class(c));
        message.measure(gtk::Orientation::Horizontal, -1).0
    };
    let toned = ["message", "toned", "tone-danger"];
    let [plain, toned_plain] = [width(&["message"]), width(&toned)];
    let theme = css_on_display(":root { --panel-border: 3px solid red; }");
    let [bordered, toned_bordered] = [width(&["message"]), width(&toned)];
    drop((theme, sheets));
    assert_eq!(bordered - plain, 6, "the panel border on both sides");
    assert_eq!(toned_plain - plain, 1, "a toned message draws the accent at its start");
    assert_eq!(toned_bordered - plain, 4, "the accent replaces the panel border's start");
}

// An unread counter takes the accent, but an untoned variant or state on it still sets the
// colour: a filled one keeps its --on-tone text, not accent on accent.
fn an_unread_counter_yields() {
    let sheets = shipped_on_display();
    let counter = |classes: &[&str]| fg(gtk::Box::default(), classes);
    let pair = |a: &[&str], b: &[&str]| [counter(a), counter(b)];
    let filled = pair(&["counter", "unread", "variant-filled"], &["variant-filled"]);
    let selected = pair(&["counter", "unread", "selected"], &["selected"]);
    let armed = pair(&["counter", "unread", "armed"], &["armed"]);
    let unread = pair(&["counter", "unread"], &["counter"]);
    // w.notifications has `.unread` too, and keeps the module's colour.
    let notifications = pair(&["notifications", "module", "unread"], &["module"]);
    // Read, a counter keeps the colours of what it is: a module, a state.
    let module = pair(&["counter", "module"], &["module"]);
    let muted = pair(&["counter", "muted"], &["muted"]);
    let emphasis = pair(&["counter", "unread", "emphasis-muted"], &["counter", "unread"]);
    drop(sheets);
    assert_eq!(module[0], module[1], "a read counter module keeps --module-fg");
    assert_eq!(muted[0], muted[1], "a read counter keeps its state's colour");
    assert_ne!(emphasis[0], emphasis[1], "emphasis applies to an unread counter");
    assert_eq!(notifications[0], notifications[1], "unread is the counter's alone");
    assert_eq!(filled[0], filled[1], "filled wins over unread");
    assert_eq!(selected[0], selected[1], "selected wins over unread");
    assert_eq!(armed[0], armed[1], "armed wins over unread");
    assert_ne!(unread[0], unread[1], "unread takes the accent");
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

fn fg(widget: impl IsA<gtk::Widget>, classes: &[&str]) -> String {
    classes.iter().for_each(|c| widget.add_css_class(c));
    widget.color().to_string()
}

/// A sheet's parse errors as `file:line: message`, loaded and taken off the display again.
fn errors_in(source: Source, root: &Path) -> Vec<String> {
    let display = gdk::Display::default().expect("a display once GTK initialized");
    let mut sheet = Stylesheet::new(source, 0, false);
    sheet.load(&display, root);
    let errors = std::mem::take(&mut sheet.errors);
    sheet.unload(&display);
    errors
}

/// An embedded stylesheet; matugen's template as matugen renders it, in `dir`.
fn source_of(name: &'static str, text: &str, dir: &Path) -> Source {
    if name != MATUGEN {
        return Source::BuiltIn(name);
    }
    let out = dir.join("colors.css");
    std::fs::write(&out, placeholders_filled(text)).expect("the temp folder is writable");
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

/// A sheet's files are what its last load read: a dropped import stops being watched.
fn files_follow_the_last_load() {
    let display = gdk::Display::default().expect("a display once GTK initialized");
    let dir = tempfile::tempdir().expect("a temp folder");
    let (main, part) = (dir.path().join("style.css"), dir.path().join("part.css"));
    std::fs::write(&part, "").expect("writable");
    std::fs::write(&main, "@import \"part.css\";").expect("writable");
    let mut sheet = Stylesheet::new(Source::File(main.clone()), 0, false);
    sheet.load(&display, dir.path());
    assert_eq!(sheet.files(), [main.clone(), part]);
    std::fs::write(&main, "").expect("writable");
    assert_eq!(sheet.files().len(), 2, "kept until the next load");
    sheet.load(&display, dir.path());
    assert_eq!(sheet.files(), [main]);
    sheet.unload(&display);
}

/// A missing optional sheet still lists its file, so creating it reloads; an import added later
/// shows up after the next load.
fn a_missing_sheet_still_lists_its_file_and_new_imports_follow() {
    let display = gdk::Display::default().expect("a display once GTK initialized");
    let dir = tempfile::tempdir().expect("a temp folder");
    let main = dir.path().join("style.css");
    let mut sheet = Stylesheet::new(Source::File(main.clone()), 0, true);
    sheet.load(&display, dir.path());
    assert_eq!(sheet.files(), std::slice::from_ref(&main));
    let part = dir.path().join("part.css");
    std::fs::write(&part, "").expect("writable");
    std::fs::write(&main, "@import \"part.css\";").expect("writable");
    sheet.load(&display, dir.path());
    assert_eq!(sheet.files(), [main, part]);
    sheet.unload(&display);
}

/// A glyph keeps its layout for a box and the context's state, and shapes again when either
/// changes.
fn a_glyph_is_shaped_again_only_when_its_box_or_context_changes() {
    let context = gtk::Label::new(None).pango_context();
    let glyph = Glyph::new('a', &context);
    let first = glyph.layout_for(16.0, 16.0).expect("a context");
    assert_eq!(Some(&first), glyph.layout_for(16.0, 16.0).as_ref(), "the same box reuses it");
    assert_ne!(Some(&first), glyph.layout_for(24.0, 24.0).as_ref(), "another box shapes again");
    let again = glyph.layout_for(16.0, 16.0).expect("a context");
    context.set_round_glyph_positions(!context.is_round_glyph_positions());
    assert_ne!(Some(&again), glyph.layout_for(16.0, 16.0).as_ref(), "a changed context does too");
}
