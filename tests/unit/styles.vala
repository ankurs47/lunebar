// CSS loading (#27): imports, stylesheets that keep their last good provider, the style set and
// its file watch, against a fake display.
using Lunebar;
using Lunebar.Testing;

LogCapture logs;

uint errors_logged () {
    return logs.count (LogLevelFlags.LEVEL_CRITICAL, "*");
}

void test_import_targets () {
    var css = """
        @import "colors.css";
        @import url(widgets.css);
        @import url( 'theme/dark.css' );
        /* @import "commented.css"; */
        .red { color: red; }
    """;
    assert_cmpstrv (CssImports.targets (css), { "colors.css", "widgets.css", "theme/dark.css" });
}

// Imports of imports, each once, cycles included; a missing file is listed but not followed.
void test_import_closure () throws Error {
    var config = new TempConfig ();
    var style = config.write ("style.css", "@import 'colors.css'; @import 'parts/a.css';");
    config.write ("colors.css", ":root { --accent: red; }");
    config.write ("parts/a.css", "@import 'b.css'; @import '../style.css';");
    assert_cmpstrv (CssImports.closure (File.new_for_path (style)), {
        style, config.file ("colors.css"), config.file ("parts/a.css"), config.file ("parts/b.css")
    });
}

// Every rule in the shipped base stylesheet parses with the minimum GTK's CSS.
void test_base_stylesheet_parses () {
    logs.clear ();
    var target = new FakeStyleTarget ();
    var sheet = new Stylesheet (target, File.new_for_uri (Styles.BASE), Styles.BASE_PRIORITY);
    assert_true (sheet.load ());
    assert_cmpuint (errors_logged (), EQ, 0);
    assert_true ("--accent" in target.css (0));
}

void test_errors_logged_at_file_and_line () throws Error {
    var config = new TempConfig ();
    var file = File.new_for_path (config.write ("style.css", "label {\n  colr: red;\n}\n"));
    logs.clear ();
    var sheet = new Stylesheet (new FakeStyleTarget (), file, Styles.USER_PRIORITY, File.new_for_path (config.path));
    assert_false (sheet.load ());
    assert_cmpuint (errors_logged (), EQ, 1);
    assert_true ("CODE_FILE=style.css\nCODE_LINE=2\n" in logs.last.fields);
}

// The first load applies even with errors; later ones replace it only once they parse.
void test_reload_keeps_the_last_good_provider () throws Error {
    var config = new TempConfig ();
    var path = config.write ("style.css", ".red { color: red; } label { colr: blue; }");
    var target = new FakeStyleTarget ();
    var sheet = new Stylesheet (target, File.new_for_path (path), Styles.USER_PRIORITY);
    sheet.load ();
    assert_cmpuint (target.providers.length, EQ, 1);
    assert_false (sheet.stale);

    FileUtils.set_contents (path, ".green { color: green; }");
    assert_true (sheet.load ());
    assert_true (".green" in target.css (0));

    FileUtils.set_contents (path, ".blue { color: blue; } label { colr: blue; }");
    assert_false (sheet.load ());
    assert_true (sheet.stale);
    assert_cmpuint (target.providers.length, EQ, 1);
    assert_true (".green" in target.css (0));

    FileUtils.set_contents (path, ".blue { color: blue; }");
    assert_true (sheet.load ());
    assert_false (sheet.stale);
    assert_true (".blue" in target.css (0));
    assert_cmpuint (target.providers.length, EQ, 1);
}

void test_missing_file_is_an_error () throws Error {
    var config = new TempConfig ();
    logs.clear ();
    var sheet = new Stylesheet (new FakeStyleTarget (), File.new_for_path (config.file ("nope.css")), 0);
    assert_false (sheet.load ());
    assert_cmpuint (errors_logged (), EQ, 1);
}

// The config folder's theme before a built-in one of the same name.
void test_theme_lookup () throws Error {
    var config = new TempConfig ();
    var dir = File.new_for_path (config.path);
    assert_cmpstr (Styles.theme_file (dir, "default").get_uri (), EQ, Styles.BUILT_IN + "themes/default/theme.css");
    assert_null (Styles.theme_file (dir, "nord"));
    var nord = config.write ("themes/nord/theme.css", "");
    assert_cmpstr (Styles.theme_file (dir, "nord").get_path (), EQ, nord);
    var mine = config.write ("themes/default/theme.css", "");
    assert_cmpstr (Styles.theme_file (dir, "default").get_path (), EQ, mine);
}

// The built-in default theme is the palette, and parses with no errors.
void test_default_theme_parses () {
    logs.clear ();
    var target = new FakeStyleTarget ();
    var sheet = new Stylesheet (target, File.new_for_uri (Styles.BUILT_IN + "themes/default/theme.css"), 0);
    assert_true (sheet.load ());
    assert_cmpuint (errors_logged (), EQ, 0);
    assert_true ("--accent" in target.css (0));
}

// A theme sets only what it changes: the default palette is under it.
void test_a_theme_sets_only_what_it_changes () throws Error {
    var config = new TempConfig ();
    config.write ("themes/mine/theme.css", ":root { --accent: #ff0000; }");
    logs.clear ();
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), "mine", false);
    assert_cmpuint (errors_logged (), EQ, 0);
    assert_true ("--surface" in target.css_at (Styles.PALETTE_PRIORITY));
    assert_true ("--accent" in target.css_at (Styles.THEME_PRIORITY));
    assert_cmpstrv (styles.watched_files (), { config.file ("themes/mine/theme.css"), config.file ("style.css") });
}

// The base, the palette, the theme, then style.css, one provider each; all follow the colour
// scheme.
void test_layers_and_color_scheme () throws Error {
    var config = new TempConfig ();
    config.write ("themes/a/theme.css", ".red { color: red; }");
    config.write ("style.css", ".blue { color: blue; }");
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), "a", true);
    assert_cmpuint (target.providers.length, EQ, 4);
    assert_true ("--radius" in target.css_at (Gtk.STYLE_PROVIDER_PRIORITY_USER + 1));
    assert_true ("--accent" in target.css_at (Gtk.STYLE_PROVIDER_PRIORITY_USER + 2));
    assert_true (".red" in target.css_at (Gtk.STYLE_PROVIDER_PRIORITY_USER + 3));
    assert_true (".blue" in target.css_at (Gtk.STYLE_PROVIDER_PRIORITY_USER + 4));

    styles.color_scheme = ColorScheme.LIGHT;
    foreach (unowned var p in target.providers) {
        int scheme;
        p.get ("prefers-color-scheme", out scheme);
        assert_cmpint (scheme, EQ, ColorScheme.LIGHT);
    }
}

void test_base_style_false_drops_the_base () throws Error {
    var config = new TempConfig ();
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), "default", false);
    // The palette alone: the default theme is the palette, so it isn't loaded twice.
    assert_cmpuint (target.providers.length, EQ, 1);
    assert_cmpuint (target.priority (0), EQ, Styles.PALETTE_PRIORITY);
    assert_nonnull (styles);
}

// style.css is optional: missing, it applies nothing and logs nothing; created, it loads.
void test_style_css_is_optional () throws Error {
    var config = new TempConfig ();
    logs.clear ();
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), "default", false);
    assert_cmpuint (errors_logged (), EQ, 0);
    assert_cmpstr (target.css_at (Styles.USER_PRIORITY), EQ, "");
    assert_cmpstrv (styles.watched_files (), { config.file ("style.css") });

    var style = config.write ("style.css", ".red { color: red; }");
    styles.reload ({ style });
    assert_true (".red" in target.css_at (Styles.USER_PRIORITY));
    FileUtils.remove (style);
    styles.reload ({ style });
    assert_cmpstr (target.css_at (Styles.USER_PRIORITY), EQ, "");
}

// Changing the theme swaps its provider and what is watched; an unknown one keeps the current.
void test_switching_themes () throws Error {
    var config = new TempConfig ();
    var a = config.write ("themes/a/theme.css", ".red { color: red; }");
    var b = config.write ("themes/b/theme.css", ".blue { color: blue; }");
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), "a", false);
    styles.theme = "b";
    assert_true (".blue" in target.css_at (Styles.THEME_PRIORITY));
    assert_cmpstrv (styles.watched_files (), { b, config.file ("style.css") });

    logs.clear ();
    styles.theme = "missing";
    assert_cmpuint (errors_logged (), EQ, 1);
    assert_true (".blue" in target.css_at (Styles.THEME_PRIORITY));
    styles.theme = "a";
    assert_true (".red" in target.css_at (Styles.THEME_PRIORITY));
    assert_cmpstrv (styles.watched_files (), { a, config.file ("style.css") });
    styles.theme = "default";
    assert_cmpstr (target.css_at (Styles.THEME_PRIORITY), EQ, "");
}

// A change to an imported file reloads the file importing it; an import added by an edit is
// watched from then on.
void test_reload_follows_imports () throws Error {
    var config = new TempConfig ();
    var style = config.write ("style.css", "@import 'colors.css'; label { color: var(--c); }");
    var colors = config.write ("colors.css", ".red { color: red; }");
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), "default", false);
    assert_cmpstrv (styles.watched_files (), { style, colors });

    FileUtils.set_contents (colors, ".blue { color: blue; }");
    styles.reload ({ colors });
    assert_true (".blue" in target.css_at (Styles.USER_PRIORITY));

    var extra = config.write ("extra.css", ".green { color: green; }");
    FileUtils.set_contents (style, "@import 'colors.css'; @import 'extra.css';");
    styles.reload ({ style });
    assert_cmpstrv (styles.watched_files (), { style, colors, extra });
    assert_true (".green" in target.css_at (Styles.USER_PRIORITY));
}

// The real watch: saving a file reloads it, an atomic save (a rename over it) included.
void test_saving_reloads () throws Error {
    var config = new TempConfig ();
    var theme = config.write ("themes/a/theme.css", ".red { color: red; }");
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), "a", false);

    FileUtils.set_contents (theme, ".blue { color: blue; }");
    wait_until (() => ".blue" in target.css_at (Styles.THEME_PRIORITY));

    var tmp = config.write ("themes/a/theme.css.tmp", ".green { color: green; }");
    FileUtils.rename (tmp, theme);
    wait_until (() => ".green" in target.css_at (Styles.THEME_PRIORITY));
    assert_nonnull (styles);
}

void test_freed_with_providers_removed () throws Error {
    var config = new TempConfig ();
    config.write ("style.css", ".red { color: red; }");
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), "default", true);
    var weak = WeakRef (styles);
    styles = null;
    assert_null (weak.get ());
    assert_cmpuint (target.providers.length, EQ, 0);
}

// Every watched file that changes is reported, a file created after the watch began included, and
// a report names each file once however many events it had. How events group into reports depends
// on timing (a slow CI runner spreads them), so that isn't checked.
void test_watch_reports_changed_files () throws Error {
    var config = new TempConfig ();
    var a = config.write ("a.css", "");
    var later = config.file ("later.css");
    var watch = new FileWatch ();
    watch.watch ({ a, later });
    var seen = new GenericSet<string> (str_hash, str_equal);
    watch.changed.connect ((paths) => {
        var once = new GenericSet<string> (str_hash, str_equal);
        foreach (unowned var p in paths) {
            assert_false (once.contains (p));
            once.add (p);
            seen.add (p);
        }
    });

    FileUtils.set_contents (a, "x");
    FileUtils.set_contents (a, "y");
    config.write ("later.css", "z");
    wait_until (() => seen.contains (a) && seen.contains (later));

    watch.watch ({});
    assert_cmpuint (watch.watched ().length, EQ, 0);
}

int main (string[] args) {
    Test.init (ref args);
    logs = new LogCapture ();
    Test.add_func ("/styles/import-targets", test_import_targets);
    add ("/styles/import-closure", test_import_closure);
    Test.add_func ("/styles/base-parses", test_base_stylesheet_parses);
    add ("/styles/errors-at-file-and-line", test_errors_logged_at_file_and_line);
    add ("/styles/reload-keeps-last-good", test_reload_keeps_the_last_good_provider);
    add ("/styles/missing-file", test_missing_file_is_an_error);
    add ("/styles/theme-lookup", test_theme_lookup);
    Test.add_func ("/styles/default-theme-parses", test_default_theme_parses);
    add ("/styles/theme-sets-only-what-it-changes", test_a_theme_sets_only_what_it_changes);
    add ("/styles/layers-and-color-scheme", test_layers_and_color_scheme);
    add ("/styles/base-style-false", test_base_style_false_drops_the_base);
    add ("/styles/style-css-optional", test_style_css_is_optional);
    add ("/styles/switching-themes", test_switching_themes);
    add ("/styles/reload-follows-imports", test_reload_follows_imports);
    add ("/styles/saving-reloads", test_saving_reloads);
    add ("/styles/freed", test_freed_with_providers_removed);
    add ("/styles/watch-reports-changed-files", test_watch_reports_changed_files);
    return Test.run ();
}
