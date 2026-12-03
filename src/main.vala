// Entry point. Until the JS runtime loads a config (#89), the bar is one placeholder top bar on
// every output.
int main (string[] args) {
    if ("--version" in args) {
        print ("lunebar %s\n", Lunebar.VERSION);
        return 0;
    }
    if (!GtkLayerShell.is_supported ()) {
        printerr ("lunebar: the compositor doesn't support wlr-layer-shell\n");
        return 1;
    }

    // Single instance is a flock on the IPC socket (ipc.md), not D-Bus.
    var app = new Gtk.Application ("dev.lunebar.Lunebar", ApplicationFlags.NON_UNIQUE);
    Lunebar.Bars? bars = null;
    app.activate.connect (() => {
        var main = new Lunebar.BarSpec ("main", (output) => new Gtk.Label (output.to_string ()));
        bars = new Lunebar.Bars (app, { main });
        bars.start ();
    });
    return app.run (null);
}
