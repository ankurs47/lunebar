// Entry point: the CLI dispatch (#32) will grow here; for now --version, --test or the bar.
int main (string[] args) {
    if ("--version" in args) {
        print ("lunebar %s\n", Lunebar.VERSION);
        return 0;
    }
    // The level comes from --log-level and the config once they exist (#32, #28).
    var filter = new Lunebar.LogFilter (Lunebar.LogLevel.INFO, Environment.get_variable ("G_MESSAGES_DEBUG"));
    Lunebar.Log.install (filter);
    try {
        Lunebar.ApiTypelib.register ();
    } catch (Error e) {
        // Fatal, so `error` rather than `failed`.
        Lunebar.Log.core.error ("can't load the API typelib: %s", e.message);
        return 1;
    }
    // Hidden: runs a JS test module (tests/js/) in the real binary, with no display or bars.
    if (args.length == 3 && args[1] == "--test") return run_test (File.new_for_commandline_arg (args[2]));
    Lunebar.ThemePin.clear_environment ();
    Gtk.init ();
    if (!GtkLayerShell.is_supported ()) {
        Lunebar.Log.core.error ("the compositor doesn't support wlr-layer-shell");
        return 1;
    }
    // `--config` comes with the CLI (#32).
    var runtime = new Lunebar.Runtime (File.new_build_filename (Environment.get_user_config_dir (), "lunebar"));
    var engine = new Lunebar.Engine (runtime);
    // Bars come when boot.js has run the config, from the main loop.
    var app = new Lunebar.Application ();
    runtime.bars_placed.connect (app.place_from);
    try {
        engine.start ();
    } catch (Error e) {
        Lunebar.Log.core.error ("can't start the JS runtime: %s", e.message);
        return 1;
    }
    var status = app.run (null);
    // The bars' content functions live in the JS context: dropped before it, then the context,
    // so LeakSanitizer sees mozjs's memory freed.
    app = null;
    runtime.release_bars ();
    engine = null;
    return status;
}

// The test module's exit status; a module that throws fails with 1.
int run_test (File file) {
    var engine = new Lunebar.Engine (new Lunebar.Runtime (file.get_parent ()));
    try {
        return engine.run_test (file);
    } catch (Error e) {
        Lunebar.Log.core.error ("%s", e.message);
        return 1;
    }
}
