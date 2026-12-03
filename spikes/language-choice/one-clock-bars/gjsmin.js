// GJS port of tools/bench/gtkmin: a 32 px layer-shell bar per output with a clock label.
imports.gi.versions.Gtk = '4.0';
imports.gi.versions.Gtk4LayerShell = '1.0';
const { Gdk, GLib, Gtk, Gtk4LayerShell: LS } = imports.gi;

const app = new Gtk.Application({ application_id: 'dev.lunebar.bench.gjsmin' });
app.connect('activate', () => {
    const mons = Gdk.Display.get_default().get_monitors();
    const labels = [];
    for (let i = 0; i < mons.get_n_items(); i++) {
        const win = new Gtk.ApplicationWindow({ application: app });
        LS.init_for_window(win); LS.set_namespace(win, 'gjsmin'); LS.set_monitor(win, mons.get_item(i));
        for (const e of [LS.Edge.TOP, LS.Edge.LEFT, LS.Edge.RIGHT]) LS.set_anchor(win, e, true);
        LS.auto_exclusive_zone_enable(win);
        win.set_default_size(-1, 32);
        const label = new Gtk.Label(); win.set_child(label); win.present();
        labels.push(label);
    }
    const tick = () => {
        const text = GLib.DateTime.new_now_local().format('%a %-d %b  %H:%M:%S');
        for (const l of labels) l.set_text(text);
        return GLib.SOURCE_CONTINUE;
    };
    tick(); GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 1, tick);
});
app.run([]);
