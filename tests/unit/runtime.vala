using Lunebar;
using Lunebar.Testing;

const string DEFAULT_CONFIG = Engine.JS + "default/init.js";

LogCapture logs;

// Runs `config`'s init.js in a fresh engine until a config runs; returns that config's URI.
string load (TempConfig config, out Runtime runtime = null, out Engine engine = null) throws Error {
    logs.clear ();
    var r = new Runtime (File.new_for_path (config.path));
    var e = new Engine (r);
    e.start ();
    wait_until (() => r.config_uri != null, 15000);
    runtime = r;
    engine = e;
    return r.config_uri;
}

string user_config (TempConfig config) {
    return File.new_for_path (config.file ("init.js")).get_uri ();
}

// The first error logged that matches the glob `pattern`; fails the test if there is none.
unowned LoggedMessage assert_logged (string pattern) {
    var spec = new PatternSpec (pattern);
    var seen = new StringBuilder ();
    foreach (unowned var m in logs.messages) {
        if ((m.level & LogLevelFlags.LEVEL_CRITICAL) != 0 && spec.match_string (m.message)) return m;
        seen.append_printf ("\n  %s", m.message);
    }
    error ("nothing logged matching '%s'; logged:%s", pattern, seen.str);
}

void test_no_init_js_loads_the_default () throws Error {
    var config = new TempConfig ();
    assert_cmpstr (load (config), EQ, DEFAULT_CONFIG);
}

// JS holds the runtime, not the engine, so dropping both frees them and the context.
void test_an_engine_and_its_runtime_are_freed () throws Error {
    var config = new TempConfig ();
    Runtime runtime;
    Engine engine;
    load (config, out runtime, out engine);
    var weak_engine = WeakRef (engine);
    var weak_runtime = WeakRef (runtime);
    engine = null;
    runtime = null;
    flush ();
    assert_null (weak_engine.get ());
    assert_null (weak_runtime.get ());
    assert_null (Runtime.get_default ());
}

// Assertions run inside the config: a throw falls back to the default, which the test sees.
void test_config_imports_lunebar_and_its_folder () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", """
        import { config_dir } from 'lunebar';
        import * as bar from 'lunebar';
        import GLib from 'gi://GLib';
        import { bars } from './parts/bars.js';
        if (config_dir !== '%s') throw new Error(`config_dir is ${config_dir}`);
        if (bar.hostname !== GLib.get_host_name()) throw new Error(`hostname is ${bar.hostname}`);
        export default Promise.resolve({ bars });
    """.printf (config.path));
    config.write ("parts/bars.js", "export const bars = { main: { position: 'bottom' } };");
    assert_cmpstr (load (config), EQ, user_config (config));
}

void test_try_import_resolves_against_the_folder () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", """
        import { try_import } from 'lunebar';
        if (await try_import('hosts/elsewhere.js') !== null) throw new Error('missing file imported');
        const host = await try_import(`hosts/${'here'}.js`);
        export default host.default;
    """);
    config.write ("hosts/here.js", "export default { theme: 'host' };");
    Runtime runtime;
    assert_cmpstr (load (config, out runtime), EQ, user_config (config));
    assert_files (runtime, config, { "init.js", "hosts/elsewhere.js", "hosts/here.js" });
}

// `runtime`'s module files are `expected`, relative to the config folder, in any order.
void assert_files (Runtime runtime, TempConfig config, string[] expected) {
    var files = new GenericArray<string> ();
    foreach (var f in runtime.module_files ()) files.add (f);
    files.sort (strcmp);
    var want = new GenericArray<string> ();
    foreach (var f in expected) want.add (config.file (f));
    want.sort (strcmp);
    assert_cmpstr (string.joinv ("|", files.data), EQ, string.joinv ("|", want.data));
}

// Every module GJS loaded, however it was imported, and nothing an import in a comment names.
void test_module_files_are_what_loaded () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", """
        import { a } from './sub/a.js';
        // import './ghost.js';
        const name = 'b';
        await import(`./sub/${name}.js`);
        await import('./sub/c.js');
        export default {};
    """);
    config.write ("sub/a.js", "import './d.js'; export const a = 1;");
    config.write ("sub/b.js", "export const b = 2;");
    config.write ("sub/c.js", "export const c = 3;");
    config.write ("sub/d.js", "export const d = 4;");
    Runtime runtime;
    assert_cmpstr (load (config, out runtime), EQ, user_config (config));
    assert_files (runtime, config, { "init.js", "sub/a.js", "sub/b.js", "sub/c.js", "sub/d.js" });
}

// A module that fails to compile never resolves; the error names it, so it's watched.
void test_module_files_include_a_broken_import () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "import './sub/ok.js';\nimport './sub/broken.js';\nexport default {};");
    config.write ("sub/ok.js", "export const ok = 1;");
    config.write ("sub/broken.js", "export const = ;");
    Runtime runtime;
    assert_cmpstr (load (config, out runtime), EQ, DEFAULT_CONFIG);
    assert_true ("sub/broken.js" in string.joinv ("|", runtime.module_files ()));
}

void test_try_import_rethrows_errors () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "import { try_import } from 'lunebar'; await try_import('broken.js'); export default {};");
    config.write ("broken.js", "export default {\n  bars: [\n};");
    assert_cmpstr (load (config), EQ, DEFAULT_CONFIG);
    assert_true ("CODE_FILE=broken.js\nCODE_LINE=3\n" in assert_logged ("SyntaxError*").fields);
}

void test_unknown_keys_fall_back_with_suggestions () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "export default { bars: { main: { positon: 'top' } }, theem: 'nord' };");
    assert_cmpstr (load (config), EQ, DEFAULT_CONFIG);
    assert_logged ("init.js: theem: unknown key (did you mean 'theme'?)");
    assert_logged ("init.js: bars.main.positon: unknown key (did you mean 'position'?)");
}

void test_a_config_without_a_default_export_falls_back () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "export const bars = {};");
    assert_cmpstr (load (config), EQ, DEFAULT_CONFIG);
    assert_logged ("init.js: no default export");
}

void test_a_throw_is_logged_at_its_line () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "import './widgets/clock.js';\nexport default {};");
    config.write ("widgets/clock.js", "\n\nthrow new TypeError('no clock');");
    assert_cmpstr (load (config), EQ, DEFAULT_CONFIG);
    assert_true ("CODE_FILE=widgets/clock.js\nCODE_LINE=3\n" in assert_logged ("TypeError: no clock*").fields);
}

// The names of the bars boot.js placed, joined by commas.
string placed (Runtime runtime) {
    string[] names = {};
    foreach (var spec in runtime.placed_bars ()) names += spec.name;
    return string.joinv (",", names);
}

void test_the_configs_bars_are_placed () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "export default { bars: { top: {}, low: { position: 'bottom' } } };");
    Runtime runtime;
    var signalled = 0;
    var r = new Runtime (File.new_for_path (config.path));
    r.bars_placed.connect (() => signalled++);
    var engine = new Engine (r);
    engine.start ();
    wait_until (() => signalled > 0, 15000);
    runtime = r;
    assert_cmpstr (placed (runtime), EQ, "top,low");
    assert_true (runtime.placed_bars ()[1].position == BarPosition.BOTTOM);
    assert_cmpint (signalled, EQ, 1);
    runtime.release_bars ();
    assert_cmpstr (placed (runtime), EQ, "");
}

void test_without_bars_a_config_gets_the_defaults () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "export default { log_level: 'info' };");
    Runtime runtime;
    assert_cmpstr (load (config, out runtime), EQ, user_config (config));
    wait_until (() => runtime.placed_bars ().length > 0);
    assert_cmpstr (placed (runtime), EQ, "main");
}

void test_bad_bar_values_fall_back_with_their_paths () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "export default { bars: { main: { position: 'left', height: 1.5 } } };");
    Runtime runtime;
    assert_cmpstr (load (config, out runtime), EQ, DEFAULT_CONFIG);
    assert_logged ("init.js: bars.main.position: expected 'top', 'bottom', got 'left'");
    assert_logged ("init.js: bars.main.height: expected a whole number of pixels, got 1.5");
    wait_until (() => runtime.placed_bars ().length > 0);
    assert_cmpstr (placed (runtime), EQ, "main");
}

void test_the_configs_theme_is_passed_on () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "export default { theme: 'nord', base_style: false };");
    Runtime runtime;
    assert_cmpstr (load (config, out runtime), EQ, user_config (config));
    assert_cmpstr (runtime.theme, EQ, "nord");
    assert_false (runtime.base_style);
}

void test_bad_theme_falls_back () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "export default { theme: '../elsewhere' };");
    Runtime runtime;
    assert_cmpstr (load (config, out runtime), EQ, DEFAULT_CONFIG);
    assert_logged ("init.js: theme: expected the name of a folder in themes/, got '../elsewhere'");
    assert_cmpstr (runtime.theme, EQ, "default");
}

// A theme signal's names reach the runtime as they change; a bad one is logged and the last stays.
void test_a_theme_signal_follows () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", """
        import { state } from 'lunebar';
        const theme = state('a');
        setTimeout(() => theme.set('b'), 50);
        setTimeout(() => theme.set('../c'), 100);
        export default { theme };
    """);
    Runtime runtime;
    // Held: the engine's context runs the timers and the theme's binding.
    Engine engine;
    assert_cmpstr (load (config, out runtime, out engine), EQ, user_config (config));
    assert_cmpstr (runtime.theme, EQ, "a");
    wait_until (() => runtime.theme == "b");
    wait_until (() => logs.count (LogLevelFlags.LEVEL_CRITICAL, "*got '../c'*") > 0);
    assert_cmpstr (runtime.theme, EQ, "b");
}

int main (string[] args) {
    Test.init (ref args);
    logs = new LogCapture ();
    try {
        ApiTypelib.register ();
    } catch (Error e) {
        error ("register: %s", e.message);
    }
    // Isolated: the 'lunebar' module imports GTK, which only the first GjsContext in a process can.
    add_isolated ("/runtime/no-init-js-loads-the-default", test_no_init_js_loads_the_default);
    add_isolated ("/runtime/an-engine-and-its-runtime-are-freed", test_an_engine_and_its_runtime_are_freed);
    add_isolated ("/runtime/config-imports-lunebar-and-its-folder", test_config_imports_lunebar_and_its_folder);
    add_isolated ("/runtime/try-import-resolves-against-the-folder", test_try_import_resolves_against_the_folder);
    add_isolated ("/runtime/try-import-rethrows-errors", test_try_import_rethrows_errors);
    add_isolated ("/runtime/module-files-are-what-loaded", test_module_files_are_what_loaded);
    add_isolated ("/runtime/module-files-include-a-broken-import", test_module_files_include_a_broken_import);
    add_isolated ("/runtime/unknown-keys-fall-back-with-suggestions", test_unknown_keys_fall_back_with_suggestions);
    add_isolated ("/runtime/a-config-without-a-default-export-falls-back", test_a_config_without_a_default_export_falls_back);
    add_isolated ("/runtime/a-throw-is-logged-at-its-line", test_a_throw_is_logged_at_its_line);
    add_isolated ("/runtime/the-configs-bars-are-placed", test_the_configs_bars_are_placed);
    add_isolated ("/runtime/without-bars-a-config-gets-the-defaults", test_without_bars_a_config_gets_the_defaults);
    add_isolated ("/runtime/bad-bar-values-fall-back-with-their-paths", test_bad_bar_values_fall_back_with_their_paths);
    add_isolated ("/runtime/the-configs-theme-is-passed-on", test_the_configs_theme_is_passed_on);
    add_isolated ("/runtime/bad-theme-falls-back", test_bad_theme_falls_back);
    add_isolated ("/runtime/a-theme-signal-follows", test_a_theme_signal_follows);
    return Test.run ();
}
