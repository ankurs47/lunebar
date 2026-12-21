// svc.notifications' swaync adapter (services.md): `swaync-client --subscribe-waybar` through
// `bar.follow` for the count and do-not-disturb, and `swaync-client` commands for the rest. The
// stream runs only while the count or DND is read, and restarts with backoff.

import { report } from '../../core/report.js';
import { exec } from '../../io/exec.js';
import { follow } from '../../reactive/follow.js';
import { Derive } from '../../reactive/signal.js';

/** @typedef {import('./index.js').Adapter} Adapter */

/**
 * The adapter, over the command `client` (a fake one in tests).
 *
 * @param {string[]} [client]
 * @returns {Adapter}
 */
export function swaync(client = ['swaync-client']) {
    const latest = follow([...client, '--subscribe-waybar'], { parse: 'json' });
    return {
        // `text` is the count; `alt` is `none`, `notification`, `dnd-none`, `dnd-notification`,
        // `inhibited-...` or `dnd-inhibited-...`.
        count: new Derive(() => Number(latest.get()?.text) || 0),
        dnd: new Derive(() => String(latest.get()?.alt ?? '').startsWith('dnd')),
        can: Object.freeze({
            panel: true,
            dnd: true,
            history: false,
            dismiss: false,
            actions: false,
        }),
        set_dnd: (on) => run([...client, on ? '-dn' : '-df']),
        toggle_panel: () => run([...client, '-t', '-sw']),
    };
}

/** @param {string[]} cmd */
function run(cmd) {
    exec(cmd).catch((e) => report(e, `notifications: ${cmd.join(' ')}`));
}
