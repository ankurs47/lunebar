// svc.notifications' mako adapter (services.md): `fr.emersion.Mako` on the daemon's connection.
// Its `Notifications` property (invalidated on each change) is the shown list; with `ListHistory`,
// read again on each change, it makes the history, whose length is the count: a popup that timed
// out still counts until it's dismissed, as in swaync. Its `Modes` holds DND as a mode.
// mako has no time on a notification and can't remove one from its history: a notification's
// time is when Lunebar first saw it, and dismissing a history entry hides it in Lunebar.

import { AsyncDerive } from './async_derive.js';
import { call_reported, daemon_proxy } from './daemon_proxy.js';
import { exec } from './exec.js';
import { report } from './report.js';
import { Derive, State } from './signal.js';

/**
 * @typedef {import('./notifications.js').Adapter} Adapter
 * @typedef {import('./notifications.js').Entry} Entry
 * @typedef {import('./notifications.js').Bus} Bus
 *
 * @typedef {object} Raw a notification as mako lists it
 * @property {number} id
 * @property {string} [app-name]
 * @property {string} [app-icon]
 * @property {string} [summary]
 * @property {string} [body]
 * @property {number} [urgency] 0 low, 1 normal, 2 critical
 * @property {Record<string, string>} [actions] label by key
 */

const AT = { path: '/fr/emersion/Mako', iface: 'fr.emersion.Mako' };
const URGENCY = /** @type {const} */ (['low', 'normal', 'critical']);

/**
 * @typedef {object} Options
 * @property {Bus} bus
 * @property {string} name the bus name mako owns
 * @property {string[]} [makoctl] the command, for dismissing one notification
 * @property {string} [dnd_mode] the mode that is DND
 */

/**
 * @param {Options} options
 * @returns {Adapter}
 */
export function mako({ bus, name, makoctl = ['makoctl'], dnd_mode = 'do-not-disturb' }) {
    const proxy = daemon_proxy(bus, name, AT);
    const prop = (/** @type {string} */ key) => proxy.get().prop(key).get();
    const seen = new Seen();
    const shown = new Derive(() => {
        const raw = prop('Notifications');
        // `null` while the proxy's properties haven't arrived: stamping an empty list then would
        // mark everything that follows as new, when it was there before Lunebar.
        if (raw === null) return null;
        return seen.stamp(/** @type {Raw[]} */ (raw));
    });
    const modes = new Derive(() => /** @type {string[] | null} */ (prop('Modes')) ?? []);
    const history = new AsyncDerive(
        function* () {
            const now = (shown.get() ?? []).map((raw) => seen.entry(raw, true));
            const hidden = seen.hidden.get();
            const past = /** @type {Raw[]} */ (yield proxy.get().call('ListHistory'));
            seen.prune([...(shown.peek() ?? []), ...past]);
            const before = past.map((raw) => seen.entry(raw, false));
            return [...now, ...before]
                .filter((e) => !hidden.has(seen.key_of(e)))
                .sort((a, b) => b.id - a.id);
        },
        { linger: 0 },
    );
    return {
        count: new Derive(() => history.get().length),
        dnd: new Derive(() => modes.get().includes(dnd_mode)),
        can: Object.freeze({ panel: true, dnd: true, history: true, dismiss: true, actions: true }),
        set_dnd: (on) => {
            const others = modes.peek()?.filter((m) => m !== dnd_mode) ?? [];
            call_reported(proxy, 'SetModes', on ? [...others, dnd_mode] : others);
        },
        history,
        dismiss: (id) => dismiss(id, { shown, history, seen, makoctl }),
        clear: () => clear(proxy, seen),
        invoke: (id, key) => {
            call_reported(proxy, 'InvokeAction', id, key).then(history.refresh);
        },
    };
}

/**
 * Dismisses a shown notification without keeping it in mako's history; hides a past one.
 *
 * @param {number} id
 * @param {{ shown: Derive, history: AsyncDerive, seen: Seen, makoctl: string[] }} where
 */
function dismiss(id, { shown, history, seen, makoctl }) {
    const raw = /** @type {Raw[]} */ (shown.peek() ?? []).find((r) => r.id === id);
    if (raw) {
        const cmd = [...makoctl, 'dismiss', '-n', String(id), '--no-history'];
        exec(cmd).catch((e) => report(e, `notifications: ${cmd.join(' ')}`));
        return;
    }
    const entry = /** @type {Entry[]} */ (history.peek() ?? []).find((e) => e.id === id);
    if (entry) seen.hide([seen.key_of(entry)]);
}

/**
 * Dismisses every shown notification, outside history, and hides every past one.
 *
 * @param {AsyncDerive} proxy
 * @param {Seen} seen
 */
function clear(proxy, seen) {
    call_reported(proxy, 'ListHistory').then((past) => {
        if (!Array.isArray(past)) return;
        seen.hide(past.map((raw) => seen.raw_key(raw)));
        call_reported(proxy, 'DismissNotifications', { all: true, history: false });
    });
}

/**
 * What Lunebar remembers of mako's notifications: when it first saw each, and the past ones
 * dismissed in the centre. Keyed by id and content, as mako's ids restart with it.
 */
class Seen {
    /** @type {Map<string, number | null>} first seen, in Unix seconds; null: before Lunebar was */
    times = new Map();
    /** @type {State<Set<string>>} */
    hidden = new State(new Set());
    /** Whether a shown list has been stamped: the first one was there before Lunebar. */
    started = false;

    /**
     * Notes when each of `list` was first seen; `list` as it was.
     *
     * @param {Raw[]} list
     */
    stamp(list) {
        const now = this.started ? Date.now() / 1000 : null;
        this.started = true;
        for (const raw of list) {
            const key = this.raw_key(raw);
            if (!this.times.has(key)) this.times.set(key, now);
        }
        return list;
    }

    /**
     * Forgets what mako no longer has.
     *
     * @param {Raw[]} all its shown and past notifications
     */
    prune(all) {
        const keys = new Set(all.map((raw) => this.raw_key(raw)));
        for (const key of this.times.keys()) if (!keys.has(key)) this.times.delete(key);
        const hidden = [...this.hidden.peek()].filter((key) => keys.has(key));
        if (hidden.length !== this.hidden.peek().size) this.hidden.set(new Set(hidden));
    }

    /** @param {string[]} keys */
    hide(keys) {
        this.hidden.set(new Set([...this.hidden.peek(), ...keys]));
    }

    /** @param {Entry} e */
    key_of(e) {
        return notification_key(e.id, e.app, e.summary, e.body);
    }

    /**
     * What `key_of` gives the entry of `raw`, without making one.
     *
     * @param {Raw} raw
     */
    raw_key(raw) {
        return notification_key(
            Number(raw.id),
            raw['app-name'] ?? '',
            raw.summary ?? '',
            raw.body ?? '',
        );
    }

    /**
     * @param {Raw} raw
     * @param {boolean} live
     * @param {number} [time] when it was first seen, else as noted (a past one never seen shown
     *   was there before Lunebar: null)
     * @returns {Entry}
     */
    entry(raw, live, time) {
        /** @type {Entry} */
        const e = {
            id: Number(raw.id),
            app: raw['app-name'] ?? '',
            app_icon: raw['app-icon'] || null,
            summary: raw.summary ?? '',
            body: raw.body ?? '',
            time: 0,
            urgency: URGENCY[raw.urgency ?? 1] ?? 'normal',
            actions: Object.entries(raw.actions ?? {}).map(([key, label]) => ({ key, label })),
            live,
        };
        e.time = time ?? this.times.get(this.raw_key(raw)) ?? null;
        return Object.freeze(e);
    }
}

/**
 * @param {number} id
 * @param {string} app
 * @param {string} summary
 * @param {string} body
 */
function notification_key(id, app, summary, body) {
    return [id, app, summary, body].join('\n');
}
