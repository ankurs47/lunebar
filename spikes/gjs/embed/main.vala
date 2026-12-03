// Spike: a single executable carrying its built-in JS and its introspection data as GResources.
Gjs.Context ctx;

int main (string[] args) {
    try {
        var bytes = resources_lookup_data ("/dev/lunebar/Lunebar-1.0.typelib", ResourceLookupFlags.NONE);
        var ns = GI.Repository.dup_default ().load_typelib (GI.Typelib.new_from_bytes (bytes), 0);
        print ("loaded typelib for namespace %s from the binary's own resources\n", ns);
    } catch (Error e) { printerr ("typelib: %s\n", e.message); return 1; }

    var app = new Gtk.Application ("dev.lunebar.spike.embed", ApplicationFlags.DEFAULT_FLAGS);
    app.activate.connect (() => {
        var win = new Gtk.ApplicationWindow (app);
        GtkLayerShell.init_for_window (win);
        GtkLayerShell.set_anchor (win, GtkLayerShell.Edge.TOP, true);
        GtkLayerShell.set_anchor (win, GtkLayerShell.Edge.LEFT, true);
        GtkLayerShell.set_anchor (win, GtkLayerShell.Edge.RIGHT, true);
        GtkLayerShell.auto_exclusive_zone_enable (win);
        win.set_default_size (-1, 32);
        Lunebar.Bar.get_default ().box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 8);
        win.set_child (Lunebar.Bar.get_default ().box);
        win.present ();
        ctx = new Gjs.Context ();
        try {
            int status;
            ctx.eval ("import('resource:///dev/lunebar/js/main.js').catch(e => logError(e));", -1, "<boot>", out status);
        } catch (Error e) { printerr ("boot: %s\n", e.message); }
        Timeout.add (1500, () => {
            int n = 0;
            for (var c = Lunebar.Bar.get_default ().box.get_first_child (); c != null; c = c.get_next_sibling ()) n++;
            print ("widgets in the bar: %d\n", n);
            app.quit ();
            return Source.REMOVE;
        });
    });
    return app.run (new string[] { args[0] });
}
