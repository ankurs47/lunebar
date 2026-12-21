// svc.notifications' dunst adapter (services.md): `org.dunstproject.cmd0` on dunst's object. Its
// properties, announced on change, give the count (`displayedLength` + `waitingLength` +
// `historyLength`: everything not dismissed) and DND (`paused`); history is
// `NotificationListHistory`, read again as `historyLength` changes, while the centre reads it. dunst lists only its history, and invokes no action by key.

import { report } from '../../core/report.js';
import { read } from '../../io/read.js';
import { AsyncDerive } from '../../reactive/async_derive.js';
import { Derive } from '../../reactive/signal.js';
import { call_reported, daemon_proxy } from './daemon_proxy.js';

/**
 * @typedef {import('./index.js').Adapter} Adapter
 * @typedef {import('./index.js').Entry} Entry
 * @typedef {import('./index.js').Bus} Bus
 *
 * @typedef {object} Raw a history entry as dunst lists it
 * @property {number} id
 * @property {string} [appname]
 * @property {string} [icon_path]
 * @property {string} [summary]
 * @property {string} [body]
 * @property {number} [timestamp] µs since boot (CLOCK_BOOTTIME)
 * @property {string} [urgency] `LOW`, `NORMAL` or `CRITICAL`
 */

const AT = { path: '/org/freedesktop/Notifications', iface: 'org.dunstproject.cmd0' };

/**
 * @typedef {object} Options
 * @property {Bus} bus
 * @property {string} name the bus name dunst owns
 * @property {() => Promise<number | null>} [uptime] seconds since boot
 */

/**
 * @param {Options} options
 * @returns {Adapter}
 */
export function dunst({ bus, name, uptime = boot_seconds }) {
    const proxy = daemon_proxy(bus, name, AT);
    const prop = (/** @type {string} */ key) => proxy.get().prop(key).get();
    const length = (/** @type {string} */ key) => Number(prop(key) ?? 0);
    const history = new AsyncDerive(
        function* () {
            length('historyLength');
            const raw = /** @type {Raw[]} */ (yield proxy.get().call('NotificationListHistory'));
            const up = /** @type {number | null} */ (yield uptime());
            return raw.map((r) => entry(r, up));
        },
        { linger: 0 },
    );
    return {
        count: new Derive(
            () => length('displayedLength') + length('waitingLength') + length('historyLength'),
        ),
        dnd: new Derive(() => prop('paused') === true),
        can: Object.freeze({
            panel: true,
            dnd: true,
            history: true,
            dismiss: true,
            actions: false,
        }),
        set_dnd: (on) => {
            const paused = proxy.peek()?.prop('paused');
            if (!paused) throw new Error('notifications: unavailable');
            paused.set(on).catch((e) => report(e, 'notifications: paused'));
        },
        history,
        dismiss: (id) => {
            call_reported(proxy, 'NotificationRemoveFromHistory', id);
        },
        clear: () => {
            call_reported(proxy, 'NotificationClearHistory');
        },
    };
}

/**
 * @param {Raw} raw
 * @param {number | null} up seconds since boot now; its time is now without it
 * @returns {Entry}
 */
function entry(raw, up) {
    const now = Date.now() / 1000;
    const ago = up === null || raw.timestamp === undefined ? 0 : up - raw.timestamp / 1e6;
    return Object.freeze({
        id: Number(raw.id),
        app: raw.appname ?? '',
        app_icon: raw.icon_path || null,
        summary: raw.summary ?? '',
        body: raw.body ?? '',
        time: now - Math.max(0, ago),
        urgency: urgency_of(raw.urgency),
        actions: [],
        live: false,
    });
}

/** @param {string | undefined} text */
function urgency_of(text) {
    const lower = text?.toLowerCase();
    return lower === 'low' || lower === 'critical' ? lower : 'normal';
}

/** Seconds since boot, from `/proc/uptime`; null if unreadable. */
async function boot_seconds() {
    const text = await read('/proc/uptime');
    const up = Number.parseFloat(String(text ?? ''));
    return Number.isFinite(up) ? up : null;
}
