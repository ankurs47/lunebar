// Spike: a Vala bar that embeds GJS for its config and reloads it by replacing the GjsContext.
Gjs.Context? ctx = null;
string config_path;
int reloads = 0;
const int RELOADS = 30;

long rss_kb () {
    string s;
    try { FileUtils.get_contents ("/proc/self/status", out s); } catch (Error e) { return -1; }
    foreach (var line in s.split ("\n")) if (line.has_prefix ("VmRSS:")) return long.parse (line.substring (6).strip ());
    return -1;
}

void load (LbHost.Host host) {
    var t = get_monotonic_time ();
    // Drop the old generation: its widgets, then its JS context.
    for (var c = host.box.get_first_child (); c != null; c = host.box.get_first_child ()) host.box.remove (c);
    if (ctx != null) { ctx.gc (); ctx = null; }
    var t_dispose = get_monotonic_time ();
    host.generation++;
    string src;
    try {
        FileUtils.get_contents (config_path, out src);
        ctx = new Gjs.Context ();
        int status;
        ctx.eval (src, -1, config_path, out status);
    } catch (Error e) { printerr ("config error: %s\n", e.message); }
    var t_end = get_monotonic_time ();
    if (host.generation == 1 || host.generation % 5 == 0)
        print ("gen %2d: dispose %6.2f ms, new context + eval %6.2f ms, RSS %ld MB\n", host.generation,
               (t_dispose - t) / 1000.0, (t_end - t_dispose) / 1000.0, rss_kb () / 1024);
}

int main (string[] args) {
    config_path = args[1];
    var app = new Gtk.Application ("dev.lunebar.spike.gjsreload", ApplicationFlags.DEFAULT_FLAGS);
    app.activate.connect (() => {
        var host = LbHost.Host.get_default ();
        var win = new Gtk.ApplicationWindow (app);
        GtkLayerShell.init_for_window (win);
        GtkLayerShell.set_anchor (win, GtkLayerShell.Edge.TOP, true);
        GtkLayerShell.set_anchor (win, GtkLayerShell.Edge.LEFT, true);
        GtkLayerShell.set_anchor (win, GtkLayerShell.Edge.RIGHT, true);
        GtkLayerShell.auto_exclusive_zone_enable (win);
        win.set_default_size (-1, 32);
        host.box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 8);
        win.set_child (host.box);
        win.present ();
        load (host);

        int n = 0;
        Timeout.add (100, () => { host.tick (++n); return Source.CONTINUE; });
        Timeout.add (500, () => {
            if (reloads++ < RELOADS) { load (host); return Source.CONTINUE; }
            // Settle, then report which generations still ran callbacks after being replaced.
            Timeout.add (2000, () => {
                int stale = 0, current = 0;
                host.hits.foreach ((k, v) => {
                    var gen = int.parse (k.split (":")[1]);
                    if (gen == host.generation) current += v; else stale += v;
                });
                host.hits.remove_all ();
                Timeout.add (1500, () => {
                    int stale2 = 0, current2 = 0;
                    host.hits.foreach ((k, v) => {
                        var gen = int.parse (k.split (":")[1]);
                        if (gen == host.generation) current2 += v; else stale2 += v;
                    });
                    print ("last 1.5 s: callbacks from the current generation %d, from replaced generations %d\n", current2, stale2);
                    var labels = 0;
                    for (var c = host.box.get_first_child (); c != null; c = c.get_next_sibling ()) labels++;
                    print ("widgets in the bar: %d (expected 1)\n", labels);
                    app.quit ();
                    return Source.REMOVE;
                });
                return Source.REMOVE;
            });
            return Source.REMOVE;
        });
    });
    return app.run (new string[] { args[0] });
}
