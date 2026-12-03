// A config generation as an ES module. It cleans up on `unload`, except one timer it forgets on purpose.
import GLib from 'gi://GLib';
import Gtk from 'gi://Gtk?version=4.0';
import LbHost from 'gi://LbHost';

const host = LbHost.Host.get_default();
const gen = host.generation;
const label = new Gtk.Label({ label: `config generation ${gen}` });
host.box.append(label);

const timer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 50, () => { host.report(gen, 'timer'); return GLib.SOURCE_CONTINUE; });
const tick = host.connect('tick', (_h, n) => { host.report(gen, 'signal'); label.label = `gen ${gen} tick ${n}`; });
// Forgotten on purpose: runs every 5 s and is never removed.
GLib.timeout_add(GLib.PRIORITY_DEFAULT, 5000, () => { host.report(gen, 'forgotten'); return GLib.SOURCE_CONTINUE; });
const junk = Array.from({ length: 20000 }, (_, i) => ({ i, s: 'x'.repeat(20) }));

const unload = host.connect('unload', () => {
    GLib.source_remove(timer);
    host.disconnect(tick);
    host.disconnect(unload);
    junk.length = 0;
});
