# PyGObject port of tools/bench/gtkmin: a 32 px layer-shell bar per output with a clock label.
import gi
gi.require_version("Gtk", "4.0"); gi.require_version("Gdk", "4.0"); gi.require_version("Gtk4LayerShell", "1.0")
from gi.repository import Gdk, GLib, Gtk, Gtk4LayerShell as LS

def bar(app, mon):
    win = Gtk.ApplicationWindow(application=app)
    LS.init_for_window(win); LS.set_namespace(win, "pymin"); LS.set_monitor(win, mon)
    for e in (LS.Edge.TOP, LS.Edge.LEFT, LS.Edge.RIGHT): LS.set_anchor(win, e, True)
    LS.auto_exclusive_zone_enable(win)
    win.set_default_size(-1, 32)
    label = Gtk.Label(); win.set_child(label); win.present()
    return label

def activate(app):
    mons = Gdk.Display.get_default().get_monitors()
    labels = [bar(app, mons.get_item(i)) for i in range(mons.get_n_items())]
    def tick():
        text = GLib.DateTime.new_now_local().format("%a %-d %b  %H:%M:%S")
        for l in labels: l.set_text(text)
        return True
    tick(); GLib.timeout_add_seconds(1, tick)

app = Gtk.Application(application_id="dev.lunebar.bench.pymin")
app.connect("activate", activate)
app.run([])
