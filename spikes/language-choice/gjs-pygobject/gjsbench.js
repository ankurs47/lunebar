// GJS (SpiderMonkey): the shared JS workload, plus calls into GLib, GTK and a Vala library via GI.
imports.gi.versions.Gtk = '4.0';
const { GLib, Gtk } = imports.gi;
const Lb = imports.gi.Lb;
const dir = GLib.path_get_dirname(imports.system.programPath);
const read = f => new TextDecoder().decode(GLib.file_get_contents(GLib.build_filenamev([dir, f]))[1]);

const now = () => GLib.get_monotonic_time();
(0, eval)(read('bench.js'));
for (const name of ['fib', 'tables', 'strings', 'closures']) {
    B[name]();
    let best = Infinity;
    for (let i = 0; i < 5; i++) { const t = now(); B[name](); best = Math.min(best, (now() - t) / 1000); }
    print(`${name.padEnd(10)} ${best.toFixed(1).padStart(8)} ms`);
}
const text = read('event.json');
const states = mkstates(300);
let n = 20000, t = now();
for (let i = 0; i < n; i++) on_event(states, text);
print(`${'ha300'.padEnd(10)} ${((now() - t) / n).toFixed(1).padStart(8)} us per event (JSON.parse in engine)`);

const jf = x => x + 1;
n = 2000000; t = now();
for (let i = 0; i < n; i++) jf(i);
print(`${'call'.padEnd(10)} ${((now() - t) * 1000 / n).toFixed(0).padStart(8)} ns per JS function call`);
const api = new Lb.Api();
n = 500000; t = now();
for (let i = 0; i < n; i++) api.add_one(i);
print(`${'gi'.padEnd(10)} ${((now() - t) * 1000 / n).toFixed(0).padStart(8)} ns per call into the Vala library (Lb.Api.add_one)`);
t = now();
for (let i = 0; i < n; i++) GLib.get_monotonic_time();
print(`${''.padEnd(10)} ${((now() - t) * 1000 / n).toFixed(0).padStart(8)} ns per GLib call`);
t = now();
for (let i = 0; i < n; i++) api.text = (i & 1) ? 'x' : 'y';
print(`${''.padEnd(10)} ${((now() - t) * 1000 / n).toFixed(0).padStart(8)} ns per GObject property set (api.text)`);
let got = 0; api.connect('changed', () => { got++; });
t = now();
for (let i = 0; i < n / 5; i++) api.emit('v');
print(`${''.padEnd(10)} ${((now() - t) * 1000 / (n / 5)).toFixed(0).padStart(8)} ns per Vala signal delivered to a JS handler`);
Gtk.init();
const lbl = new Gtk.Label();
n = 200000; t = now();
for (let i = 0; i < n; i++) lbl.set_text((i & 1) ? 'x' : 'y');
print(`${''.padEnd(10)} ${((now() - t) * 1000 / n).toFixed(0).padStart(8)} ns per Gtk.Label.set_text`);
