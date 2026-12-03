// Spike, design 2: one long-lived GjsContext; each reload imports the config as a new ES module
// (a fresh URL per generation) after the old generation cleans up on `unload`.
Gjs.Context ctx;
string config_path;
int reloads = 0;
const int RELOADS = 100;

long rss_kb () {
    string s;
    try { FileUtils.get_contents ("/proc/self/status", out s); } catch (Error e) { return -1; }
    foreach (var line in s.split ("\n")) if (line.has_prefix ("VmRSS:")) return long.parse (line.substring (6).strip ());
    return -1;
}

void load (LbHost.Host host) {
    var t = get_monotonic_time ();
    host.unload ();
    for (var c = host.box.get_first_child (); c != null; c = host.box.get_first_child ()) host.box.remove (c);
    host.generation++;
    try {
        int status;
        var js = "import('file://%s?gen=%d').catch(e => logError(e));".printf (config_path, host.generation);
        ctx.eval (js, -1, "<reload>", out status);
    } catch (Error e) { printerr ("reload error: %s\n", e.message); }
    if (host.generation % 10 == 0) ctx.gc ();
    if (host.generation == 1 || host.generation % 20 == 0)
        print ("gen %3d: unload + import %6.2f ms (the import finishes asynchronously), RSS %ld MB\n",
               host.generation, (get_monotonic_time () - t) / 1000.0, rss_kb () / 1024);
}

void report (LbHost.Host host, string when) {
    int current = 0, stale = 0, stale_gens = 0;
    var seen = new HashTable<int, bool> (direct_hash, direct_equal);
    host.hits.foreach ((k, v) => {
        var gen = int.parse (k.split (":")[1]);
        if (gen == host.generation) current += v;
        else { stale += v; if (!seen.contains (gen)) { seen[gen] = true; stale_gens++; } }
    });
    var labels = 0;
    for (var c = host.box.get_first_child (); c != null; c = c.get_next_sibling ()) labels++;
    print ("%s: callbacks from the current generation %d; from %d replaced generations %d; widgets in the bar %d\n",
           when, current, stale_gens, stale, labels);
    host.hits.remove_all ();
}

int main (string[] args) {
    config_path = args[1];
    var app = new Gtk.Application ("dev.lunebar.spike.gjsreload2", ApplicationFlags.DEFAULT_FLAGS);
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
        var t = get_monotonic_time ();
        ctx = new Gjs.Context ();
        print ("context created in %.2f ms\n", (get_monotonic_time () - t) / 1000.0);
        load (host);

        int n = 0;
        Timeout.add (100, () => { host.tick (++n); return Source.CONTINUE; });
        Timeout.add (200, () => {
            if (reloads++ < RELOADS) { load (host); return Source.CONTINUE; }
            Timeout.add (1000, () => { host.hits.remove_all (); return Source.REMOVE; });
            Timeout.add (2500, () => { report (host, "after reloads, last 1.5 s"); app.quit (); return Source.REMOVE; });
            return Source.REMOVE;
        });
    });
    return app.run (new string[] { args[0] });
}
