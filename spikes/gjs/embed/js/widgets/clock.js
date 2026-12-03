// A built-in widget, shipped inside the binary.
import GLib from 'gi://GLib';
import Gtk from 'gi://Gtk?version=4.0';

export function clock({format = '%H:%M:%S'} = {}) {
    const label = new Gtk.Label();
    const tick = () => { label.label = GLib.DateTime.new_now_local().format(format); return GLib.SOURCE_CONTINUE; };
    tick();
    GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 1, tick);
    return label;
}
