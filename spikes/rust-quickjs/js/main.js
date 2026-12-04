// The spike bar: a clock, a click counter and the load average on every monitor.
import { button, every, label, Owner, run_blocking, signal } from './host.js';

const host = globalThis.__host;
const root = new Owner(null);

root.run(() => {
    const now = signal(host.now('%a %-d %b  %H:%M:%S'));
    const clicks = signal(0);
    const load = signal('');
    every(1000, () => now(host.now('%a %-d %b  %H:%M:%S')));
    every(5000, () => refresh_load(load));
    refresh_load(load);

    for (let bar = 0; bar < host.bar_count(); bar++) {
        host.add_to_bar(label(() => now()).id, bar);
        host.add_to_bar(label(() => `load ${load()}`).id, bar);
        const counter = button(() => `clicks: ${clicks()}`, {
            on_clicked: () => clicks(clicks() + 1),
        });
        host.add_to_bar(counter.id, bar);
    }
});

async function refresh_load(load) {
    try {
        load((await run_blocking('read', '/proc/loadavg')).split(' ').slice(0, 3).join(' '));
    } catch (e) {
        console.warn('loadavg:', e.message);
    }
}
