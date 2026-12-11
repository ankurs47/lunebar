// `svc.notifications` (services.md): the notification daemon's count, do-not-disturb and history.
// The freedesktop spec covers sending only, so the daemon owning `org.freedesktop.Notifications`
// is named by `GetServerInformation()` and picks an adapter (swaync.js, mako.js, dunst.js); one
// without an adapter leaves the service unavailable. Written in JS; like every service it runs
// only while read, and the history only while the centre (or anything else) reads it.
import { AsyncDerive } from './async_derive.js';
import { dbus } from './dbus.js';
import { dropdown } from './dropdowns.js';
import { dunst } from './dunst.js';
import { host } from './host.js';
import { mako } from './mako.js';
import { root } from './owner.js';
import { Derive } from './signal.js';
import { source } from './source.js';
import { swaync } from './swaync.js';

/**
 * @typedef {import('./signal.js').Signal} Signal
 * @typedef {(typeof dbus)['session']} Bus
 * @typedef {Awaited<ReturnType<Bus['proxy']>>} Proxy
 *
 * @typedef {object} Can what the daemon lets Lunebar do
 * @property {boolean} panel open a panel: the daemon's, or Lunebar's centre where it has none
 * @property {boolean} dnd
 * @property {boolean} history list its notifications, for Lunebar's centre
 * @property {boolean} dismiss `dismiss(id)` and `clear()`
 * @property {boolean} actions `invoke(id, key)` on a shown notification
 *
 * @typedef {object} Entry a notification in `history`
 * @property {number} id the daemon's
 * @property {string} app
 * @property {string | null} app_icon an icon name or a path
 * @property {string} summary
 * @property {string} body
 * @property {number | null} time Unix seconds; null when unknown
 * @property {'low' | 'normal' | 'critical'} urgency
 * @property {{ key: string, label: string }[]} actions
 * @property {boolean} live shown by the daemon now; only its actions can be invoked
 *
 * @typedef {object} Adapter what a daemon gives svc.notifications
 * @property {Signal} count of the notifications it shows or holds back
 * @property {Signal} dnd
 * @property {Readonly<Can>} can
 * @property {(on: boolean) => void} set_dnd
 * @property {() => void} [toggle_panel] the daemon's own panel; Lunebar's centre without it
 * @property {Signal} [history] of `Entry[]`, newest first
 * @property {(id: number) => void} [dismiss]
 * @property {() => void} [clear]
 * @property {(id: number, key: string) => void} [invoke]
 */

const BUS_NAME = 'org.freedesktop.Notifications';

/** Each daemon by the server name it gives `GetServerInformation()`. */
const SERVERS = /** @type {Record<string, string>} */ ({ SwayNotificationCenter: 'swaync' });

/** @type {Readonly<Can>} */
const NONE = Object.freeze({
    panel: false,
    dnd: false,
    history: false,
    dismiss: false,
    actions: false,
});

/** Server names logged as unsupported, once each. */
const logged = new Set();

/**
 * `svc.notifications.dnd`: the daemon's DND; `set(on)` asks the daemon, and the value moves when
 * it confirms.
 */
class Dnd extends Derive {
    /**
     * @param {() => boolean} fn
     * @param {(on: boolean) => void} write
     */
    constructor(fn, write) {
        super(fn);
        this.write = write;
    }

    /** @param {boolean} on */
    set(on) {
        if (on !== this.peek()) this.write(on);
    }
}

/**
 * @typedef {object} Where where the daemon is; tests point it at a fake
 * @property {Bus} [bus]
 * @property {string} [name]
 * @property {string} [path]
 * @property {string} [iface]
 * @property {Record<string, Adapter>} [adapters] by daemon
 * @property {() => void} [open_centre] Lunebar's centre, for a daemon without a panel
 */

/**
 * The service, made under the root owner: it lives for the runtime.
 *
 * @param {Where} [where]
 */
export function notifications(where = {}) {
    return root.run(() => make(where));
}

/** @param {Where} where */
function make({ bus = dbus.session, name = BUS_NAME, path, iface, adapters, open_centre }) {
    const known = adapters ?? {
        swaync: swaync(),
        mako: mako({ bus, name }),
        dunst: dunst({ bus, name }),
    };
    const at = { path: path ?? '/org/freedesktop/Notifications', iface: iface ?? BUS_NAME };
    const daemon = detect(bus, name, at, known);
    const adapter = new Derive(() => {
        const d = daemon.get();
        return typeof d === 'string' ? (known[d] ?? null) : null;
    });
    const now = () => adapter.peek() ?? null;
    const centre = open_centre ?? (() => dropdown.toggle('notifications'));
    return {
        available: new Derive(() => adapter.get() !== null),
        daemon,
        count: new Derive(() => adapter.get()?.count.get() ?? 0),
        dnd: new Dnd(
            () => adapter.get()?.dnd.get() ?? false,
            (on) => usable(now(), 'dnd').set_dnd(on),
        ),
        can: new Derive(() => adapter.get()?.can ?? NONE),
        history: new Derive(() => adapter.get()?.history?.get() ?? []),
        toggle_panel: () => (usable(now(), 'panel').toggle_panel ?? centre)(),
        dismiss: (/** @type {number} */ id) => usable(now(), 'dismiss').dismiss?.(id),
        clear: () => usable(now(), 'dismiss').clear?.(),
        invoke: (/** @type {number} */ id, /** @type {string} */ key) =>
            usable(now(), 'actions').invoke?.(id, key),
    };
}

/**
 * The adapter, if it can do `ability`; else throws.
 *
 * @param {Adapter | null} adapter
 * @param {keyof Can} ability
 */
function usable(adapter, ability) {
    if (adapter === null) throw new Error('notifications: unavailable');
    if (!adapter.can[ability]) throw new Error(`notifications: the daemon has no ${ability}`);
    return adapter;
}

/**
 * The daemon owning `name`, kept current: one of `known`'s keys, or `null` while none or an
 * unsupported one owns it.
 *
 * @param {Bus} bus
 * @param {string} name
 * @param {{ path: string, iface: string }} at
 * @param {Record<string, Adapter>} known
 */
function detect(bus, name, at, known) {
    // The watch is the source's value, so it runs while the detection reads it.
    const watch = source((set) => set(bus.watch_name(name)));
    return new AsyncDerive(
        function* () {
            if (!watch.get().get()) return null;
            const proxy = /** @type {Proxy} */ (yield bus.proxy(name, at));
            const [server] = /** @type {unknown[]} */ (yield proxy.call('GetServerInformation'));
            return daemon_of(String(server), known);
        },
        { init: undefined, linger: 0 },
    );
}

/**
 * @param {string} server
 * @param {Record<string, Adapter>} known
 */
function daemon_of(server, known) {
    const daemon = SERVERS[server] ?? server;
    if (daemon in known) return daemon;
    if (!logged.has(server)) {
        logged.add(server);
        host.log(
            'info',
            'notifications',
            null,
            null,
            0,
            `no support for ${server}'s count and DND`,
        );
    }
    return null;
}
