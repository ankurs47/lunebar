// A config generation: builds a label, starts a raw GLib timer and connects to a host signal.
imports.gi.versions.Gtk = '4.0';
const { GLib, Gtk } = imports.gi;
const host = imports.gi.LbHost.Host.get_default();
const gen = host.generation;
const label = new Gtk.Label({ label: `config generation ${gen}` });
host.box.append(label);
GLib.timeout_add(GLib.PRIORITY_DEFAULT, 50, () => { host.report(gen, 'timer'); return GLib.SOURCE_CONTINUE; });
host.connect('tick', (_h, n) => { host.report(gen, 'signal'); label.label = `gen ${gen} tick ${n}`; });
// Some garbage, so each generation has a heap worth collecting.
globalThis.junk = Array.from({ length: 20000 }, (_, i) => ({ i, s: 'x'.repeat(20) }));
