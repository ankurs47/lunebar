// A wide `w.each` (#127): 1000 rows of two field labels, every row's field changed per update.
// Needs a display: tools/bench/run.sh target/release/lunebar --test tools/bench/each.js
import { host } from 'lunebar:/lunebar/core/host.js';
import { info } from 'lunebar:/lunebar/core/paths.js';
import { flush } from 'lunebar:/lunebar/reactive/effect.js';
import { Owner, root } from 'lunebar:/lunebar/reactive/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { state, w } from 'lunebar';

if (!info.display) host.exit(77);

const ROWS = 1000;
const rows = (/** @type {number} */ n) =>
    Array.from({ length: ROWS }, (_, id) => ({ id, title: `row ${id}`, n }));

const items = state(rows(0));
const owner = new Owner(root);
const t0 = host.monotonic_us();
build(
    w.column([w.each(items, (/** @type {any} */ f) => w.row([f.title, f.n]))]),
    new Mount({ owner }),
);
const mount_ms = (host.monotonic_us() - t0) / 1000;

let best = Infinity;
for (let i = 1; i <= 50; i++) {
    items.set(rows(i));
    const t = host.monotonic_us();
    flush();
    best = Math.min(best, (host.monotonic_us() - t) / 1000);
}
owner.dispose();
host.print(
    JSON.stringify({ each_mount_ms: mount_ms.toFixed(1), each_update_ms: best.toFixed(3) }),
    false,
);
