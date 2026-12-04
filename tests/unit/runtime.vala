using Lunebar;
using Lunebar.Testing;

const string DEFAULT_CONFIG = Runtime.JS + "default/init.js";

LogCapture logs;

// Runs `config`'s init.js in a fresh runtime; returns the URI that loaded.
string load (TempConfig config, out Runtime runtime = null) throws Error {
    var r = new Runtime (File.new_for_path (config.path));
    string? uri = null;
    Error? failure = null;
    var done = false;
    r.load.begin ((obj, res) => {
        try {
            uri = r.load.end (res);
        } catch (Error e) {
            failure = e;
        }
        done = true;
    });
    wait_until (() => done, 15000);
    runtime = r;
    if (failure != null) throw failure;
    return uri;
}

string user_config (TempConfig config) {
    return File.new_for_path (config.file ("init.js")).get_uri ();
}

void assert_logged (string pattern) {
    if (logs.count (LogLevelFlags.LEVEL_CRITICAL, pattern) == 0) {
        var seen = new StringBuilder ();
        foreach (unowned var m in logs.messages) seen.append_printf ("\n  %s", m.message);
        error ("nothing logged matching '%s'; logged:%s", pattern, seen.str);
    }
}

void test_no_init_js_loads_the_default () throws Error {
    var config = new TempConfig ();
    assert_cmpstr (load (config), EQ, DEFAULT_CONFIG);
}

// JS holds the Host, not the Runtime, so dropping the runtime frees it and its context.
void test_a_loaded_runtime_is_freed () throws Error {
    var config = new TempConfig ();
    Runtime runtime;
    load (config, out runtime);
    var weak = WeakRef (runtime);
    runtime = null;
    flush ();
    assert_null (weak.get ());
    assert_null (Host.get_default ());
}

// Assertions run inside the config: a throw falls back to the default, which the test sees.
void test_config_imports_lunebar_and_its_folder () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", """
        import bar from 'lunebar';
        import GLib from 'gi://GLib';
        import { bars } from './parts/bars.js';
        if (bar.config_dir !== '%s') throw new Error(`config_dir is ${bar.config_dir}`);
        if (bar.hostname !== GLib.get_host_name()) throw new Error(`hostname is ${bar.hostname}`);
        export default Promise.resolve({ bars });
    """.printf (config.path));
    config.write ("parts/bars.js", "export const bars = { main: { position: 'bottom' } };");
    assert_cmpstr (load (config), EQ, user_config (config));
}

void test_try_import_resolves_against_the_folder () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", """
        import bar from 'lunebar';
        if (await bar.try_import('hosts/elsewhere.js') !== null) throw new Error('missing file imported');
        const host = await bar.try_import(`hosts/${'here'}.js`);
        export default host.default;
    """);
    config.write ("hosts/here.js", "export default { style: ['host.css'] };");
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
    config.write ("init.js", "import bar from 'lunebar'; await bar.try_import('broken.js'); export default {};");
    config.write ("broken.js", "export default {\n  bars: [\n};");
    assert_cmpstr (load (config), EQ, DEFAULT_CONFIG);
    assert_logged ("SyntaxError*");
    assert_true ("CODE_FILE=broken.js\nCODE_LINE=3\n" in logs.last.fields);
}

void test_unknown_keys_fall_back_with_suggestions () throws Error {
    var config = new TempConfig ();
    config.write ("init.js", "export default { bars: { main: { positon: 'top' } }, styles: [] };");
    assert_cmpstr (load (config), EQ, DEFAULT_CONFIG);
    assert_logged ("init.js: styles: unknown key (did you mean 'style'?)");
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
    assert_logged ("TypeError: no clock*");
    assert_true ("CODE_FILE=widgets/clock.js\nCODE_LINE=3\n" in logs.last.fields);
}

int main (string[] args) {
    Test.init (ref args);
    logs = new LogCapture ();
    try {
        ApiTypelib.register ();
    } catch (Error e) {
        error ("register: %s", e.message);
    }
    add ("/runtime/no-init-js-loads-the-default", test_no_init_js_loads_the_default);
    add ("/runtime/a-loaded-runtime-is-freed", test_a_loaded_runtime_is_freed);
    add ("/runtime/config-imports-lunebar-and-its-folder", test_config_imports_lunebar_and_its_folder);
    add ("/runtime/try-import-resolves-against-the-folder", test_try_import_resolves_against_the_folder);
    add ("/runtime/try-import-rethrows-errors", test_try_import_rethrows_errors);
    add ("/runtime/module-files-are-what-loaded", test_module_files_are_what_loaded);
    add ("/runtime/module-files-include-a-broken-import", test_module_files_include_a_broken_import);
    add ("/runtime/unknown-keys-fall-back-with-suggestions", test_unknown_keys_fall_back_with_suggestions);
    add ("/runtime/a-config-without-a-default-export-falls-back", test_a_config_without_a_default_export_falls_back);
    add ("/runtime/a-throw-is-logged-at-its-line", test_a_throw_is_logged_at_its_line);
    return Test.run ();
}
