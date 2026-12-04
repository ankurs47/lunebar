// Entry point: the CLI dispatch (#32) will grow here; for now --version or the bar.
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
    Gtk.init ();
    if (!GtkLayerShell.is_supported ()) {
        Lunebar.Log.core.error ("the compositor doesn't support wlr-layer-shell");
        return 1;
    }
    // Until the JS runtime loads a config (#89): one placeholder top bar on every output.
    var main = new Lunebar.BarSpec ("main", (output) => new Gtk.Label (output.to_string ()));
    return new Lunebar.Application ({ main }).run (null);
}
