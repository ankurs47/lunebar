// Entry point: the CLI dispatch (#32) will grow here; for now --version or the bar.
int main (string[] args) {
    if ("--version" in args) {
        print ("lunebar %s\n", Lunebar.VERSION);
        return 0;
    }
    Gtk.init ();
    if (!GtkLayerShell.is_supported ()) {
        printerr ("lunebar: the compositor doesn't support wlr-layer-shell\n");
        return 1;
    }
    // Until the JS runtime loads a config (#89): one placeholder top bar on every output.
    var main = new Lunebar.BarSpec ("main", (output) => new Gtk.Label (output.to_string ()));
    return new Lunebar.Application ({ main }).run (null);
}
