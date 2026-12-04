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

void test_resolve () {
    var dir = File.new_for_path ("/cfg/lunebar");
    var home = Environment.get_home_dir ();
    assert_cmpstr (Styles.resolve (dir, "style.css").get_path (), EQ, "/cfg/lunebar/style.css");
    assert_cmpstr (Styles.resolve (dir, "themes/a.css").get_path (), EQ, "/cfg/lunebar/themes/a.css");
    assert_cmpstr (Styles.resolve (dir, "/etc/a.css").get_path (), EQ, "/etc/a.css");
    assert_cmpstr (Styles.resolve (dir, "~/a.css").get_path (), EQ, Path.build_filename (home, "a.css"));
}

// The base under the config's files, one provider each, in order; all follow the colour scheme.
void test_layers_and_color_scheme () throws Error {
    var config = new TempConfig ();
    config.write ("a.css", ".red { color: red; }");
    config.write ("b.css", ".blue { color: blue; }");
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), { "a.css", "b.css" }, true);
    assert_cmpuint (target.providers.length, EQ, 3);
    assert_cmpuint (target.priority (0), EQ, Gtk.STYLE_PROVIDER_PRIORITY_USER + 1);
    assert_cmpuint (target.priority (1), EQ, Gtk.STYLE_PROVIDER_PRIORITY_USER + 2);
    assert_cmpuint (target.priority (2), EQ, Gtk.STYLE_PROVIDER_PRIORITY_USER + 2);
    assert_true (".red" in target.css (1));

    styles.color_scheme = Gtk.InterfaceColorScheme.LIGHT;
    foreach (unowned var p in target.providers) {
        Gtk.InterfaceColorScheme scheme;
        p.get ("prefers-color-scheme", out scheme);
        assert_true (scheme == Gtk.InterfaceColorScheme.LIGHT);
    }
}

void test_base_style_false_drops_the_base () throws Error {
    var config = new TempConfig ();
    config.write ("style.css", ".red { color: red; }");
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), { "style.css" }, false);
    assert_cmpuint (target.providers.length, EQ, 1);
    assert_cmpuint (target.priority (0), EQ, Styles.USER_PRIORITY);
    assert_nonnull (styles);
}

// A change to an imported file reloads the file importing it; an import added by an edit is
// watched from then on.
void test_reload_follows_imports () throws Error {
    var config = new TempConfig ();
    var style = config.write ("style.css", "@import 'colors.css'; label { color: var(--c); }");
    var colors = config.write ("colors.css", ".red { color: red; }");
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), { "style.css" }, false);
    assert_cmpstrv (styles.watched_files (), { style, colors });

    FileUtils.set_contents (colors, ".blue { color: blue; }");
    styles.reload ({ colors });
    assert_true (".blue" in target.css (0));

    var extra = config.write ("extra.css", ".green { color: green; }");
    FileUtils.set_contents (style, "@import 'colors.css'; @import 'extra.css';");
    styles.reload ({ style });
    assert_cmpstrv (styles.watched_files (), { style, colors, extra });
    assert_true (".green" in target.css (0));
}

// The real watch: saving a file reloads it, an atomic save (a rename over it) included.
void test_saving_reloads () throws Error {
    var config = new TempConfig ();
    var style = config.write ("style.css", ".red { color: red; }");
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), { "style.css" }, false);

    FileUtils.set_contents (style, ".blue { color: blue; }");
    wait_until (() => ".blue" in target.css (0));

    var tmp = config.write ("style.css.tmp", ".green { color: green; }");
    FileUtils.rename (tmp, style);
    wait_until (() => ".green" in target.css (0));
    assert_nonnull (styles);
}

void test_freed_with_providers_removed () throws Error {
    var config = new TempConfig ();
    config.write ("style.css", ".red { color: red; }");
    var target = new FakeStyleTarget ();
    var styles = new Styles (target, File.new_for_path (config.path), { "style.css" }, true);
    var weak = WeakRef (styles);
    styles = null;
    assert_null (weak.get ());
    assert_cmpuint (target.providers.length, EQ, 0);
}

void test_watch_reports_each_file_once_per_save () throws Error {
    var config = new TempConfig ();
    var a = config.write ("a.css", "");
    var watch = new FileWatch ();
    watch.watch ({ a, config.file ("later.css") });
    var reports = 0;
    string[] reported = {};
    watch.changed.connect ((paths) => {
        reports++;
        reported = paths;
    });

    FileUtils.set_contents (a, "x");
    FileUtils.set_contents (a, "y");
    config.write ("later.css", "z");
    wait_until (() => reports > 0);
    // Nothing more comes once the events have settled.
    var settled = get_monotonic_time () + FileWatch.SETTLE_MS * 2000;
    wait_until (() => get_monotonic_time () > settled);
    assert_cmpint (reports, EQ, 1);
    assert_cmpuint (reported.length, EQ, 2);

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
    Test.add_func ("/styles/resolve", test_resolve);
    add ("/styles/layers-and-color-scheme", test_layers_and_color_scheme);
    add ("/styles/base-style-false", test_base_style_false_drops_the_base);
    add ("/styles/reload-follows-imports", test_reload_follows_imports);
    add ("/styles/saving-reloads", test_saving_reloads);
    add ("/styles/freed", test_freed_with_providers_removed);
    add ("/styles/watch-settles", test_watch_reports_each_file_once_per_save);
    return Test.run ();
}
