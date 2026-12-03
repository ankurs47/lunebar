// One-clock bar, the GTK4 counterpart of tools/bench/qsmin: a 32 px gtk4-layer-shell bar on every
// output with a label updated each second. Nothing else, so its memory is the floor a GTK4 bar
// starts from.
//   valac -X -O2 --pkg gtk4 --pkg gtk4-layer-shell-0 gtkmin.vala -o gtkmin
//   tools/bench/run.sh tools/bench/measure.sh gtkmin 15 30 -- tools/bench/gtkmin/gtkmin
Gtk.Label[] labels;

bool tick () {
    var text = new DateTime.now_local ().format ("%a %-d %b  %H:%M:%S");
    foreach (var l in labels) l.set_text (text);
    return Source.CONTINUE;
}

void activate (Gtk.Application app) {
    var mons = Gdk.Display.get_default ().get_monitors ();
    for (uint i = 0; i < mons.get_n_items (); i++) {
        var mon = (Gdk.Monitor) mons.get_item (i);
        var win = new Gtk.ApplicationWindow (app);
        GtkLayerShell.init_for_window (win);
        GtkLayerShell.set_namespace (win, "valamin");
        GtkLayerShell.set_monitor (win, mon);
        GtkLayerShell.set_anchor (win, GtkLayerShell.Edge.TOP, true);
        GtkLayerShell.set_anchor (win, GtkLayerShell.Edge.LEFT, true);
        GtkLayerShell.set_anchor (win, GtkLayerShell.Edge.RIGHT, true);
        GtkLayerShell.auto_exclusive_zone_enable (win);
        win.set_default_size (-1, 32);
        var label = new Gtk.Label (null);
        win.set_child (label);
        win.present ();
        labels += label;
    }
    tick ();
    Timeout.add_seconds (1, tick);
}

int main () {
    var app = new Gtk.Application ("dev.lunebar.bench.valamin", ApplicationFlags.DEFAULT_FLAGS);
    app.activate.connect (() => activate (app));
    return app.run (null);
}
