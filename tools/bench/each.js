// A wide `w.each` (#127): 1000 rows of two field labels, every row's field changed per update.
// Needs a display: tools/bench/run.sh builddir/src/lunebar --test tools/bench/each.js
import GLib from 'gi://GLib';
import Gtk from 'gi://Gtk?version=4.0';
import { flush } from 'resource:///dev/lunebar/js/lunebar/effect.js';
import { Owner, root } from 'resource:///dev/lunebar/js/lunebar/owner.js';
import { build, Mount } from 'resource:///dev/lunebar/js/lunebar/widgets/mount.js';
import { state, w } from 'lunebar';

Gtk.init();

const ROWS = 1000;
const rows = (/** @type {number} */ n) =>
    Array.from({ length: ROWS }, (_, id) => ({ id, title: `row ${id}`, n }));

const items = state(rows(0));
const owner = new Owner(root);
const t0 = GLib.get_monotonic_time();
build(
    w.column([w.each(items, (/** @type {any} */ f) => w.row([f.title, f.n]))]),
    new Mount({ owner }),
);
const mount_ms = (GLib.get_monotonic_time() - t0) / 1000;

let best = Infinity;
for (let i = 1; i <= 50; i++) {
    items.set(rows(i));
    const t = GLib.get_monotonic_time();
    flush();
    best = Math.min(best, (GLib.get_monotonic_time() - t) / 1000);
}
owner.dispose();
print(JSON.stringify({ each_mount_ms: mount_ms.toFixed(1), each_update_ms: best.toFixed(3) }));
