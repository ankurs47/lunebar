// `svc.notifications` (services.md): the notification daemon's count, do-not-disturb and history.
// The freedesktop spec covers sending only, so the daemon owning `org.freedesktop.Notifications`
// is named by `GetServerInformation()` and picks an adapter (swaync.js, mako.js, dunst.js); one
// without an adapter leaves the service unavailable. Written in JS; like every service it runs
// only while read, and the history only while the centre (or anything else) reads it.
import { AsyncDerive } from './async_derive.js';
import { service } from './custom_service.js';
import { dbus } from './dbus.js';
import { dropdown } from './dropdowns.js';
import { dunst } from './dunst.js';
import { effect } from './effect.js';
import { host } from './host.js';
import { mako } from './mako.js';
import { on_cleanup } from './owner.js';
import { Derive, PENDING, State } from './signal.js';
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
 * @property {string} [service] the service's name, `notifications`; one per runtime
 * @property {Bus} [bus]
 * @property {string} [name]
 * @property {string} [path]
 * @property {string} [iface]
 * @property {Record<string, Adapter>} [adapters] by daemon
 * @property {() => void} [open_centre] Lunebar's centre, for a daemon without a panel
 */

/**
 * The service: one feed follows the daemon and mirrors its adapter's signals, so the whole runs
 * only while something reads one, and stops `linger` after.
 *
 * @param {Where} [where]
 */
export function notifications({
    service: service_name = 'notifications',
    bus = dbus.session,
    name = BUS_NAME,
    path,
    iface,
    adapters,
    open_centre,
} = {}) {
    return service(service_name, ({ available, feed }) => {
        const at = { path: path ?? '/org/freedesktop/Notifications', iface: iface ?? BUS_NAME };
        const centre = open_centre ?? (() => dropdown.toggle('notifications'));
        // Made once: the adapters are lazy, and mako's remembers what it has seen across restarts.
        const known = adapters ?? {
            swaync: swaync(),
            mako: mako({ bus, name }),
            dunst: dunst({ bus, name }),
        };
        /** @type {Adapter | null} the daemon's, while its feed runs */
        let current = null;
        const daemon = feed(
            'daemon',
            ({ ready }) => {
                const detected = detect(bus, name, at, known);
                on_cleanup(() => {
                    current = null;
                    available.set(false);
                });
                follow_daemon(detected, known, fields, ready, (a) => {
                    current = a;
                    available.set(a !== null);
                });
            },
            // No linger: as before the port, a stopped bell lets go of the bus and the daemon's
            // stream at once, rather than 10 s later.
            { linger: 0 },
        );
        // Its own feed, so the daemon's history is only followed while something reads it.
        const past = feed(
            'history',
            ({ ready }) => {
                follow_field(
                    fields.history,
                    () => adapter_of(fields.daemon.get(), known)?.history?.get() ?? [],
                    ready,
                );
            },
            { linger: 0 },
        );
        const fields = {
            daemon: daemon.state(/** @type {string | null} */ (null)),
            count: daemon.state(0),
            dnd: daemon.state(false),
            can: daemon.state(/** @type {Readonly<Can>} */ (NONE)),
            history: past.state(/** @type {Entry[]} */ ([])),
        };
        available.set(false);
        const now = () => current;
        return {
            daemon: fields.daemon,
            count: fields.count,
            dnd: new Dnd(
                () => fields.dnd.get(),
                (on) => usable(now(), 'dnd').set_dnd(on),
            ),
            can: fields.can,
            history: fields.history,
            toggle_panel: () => (usable(now(), 'panel').toggle_panel ?? centre)(),
            dismiss: (/** @type {number} */ id) => usable(now(), 'dismiss').dismiss?.(id),
            clear: () => usable(now(), 'dismiss').clear?.(),
            invoke: (/** @type {number} */ id, /** @type {string} */ key) =>
                usable(now(), 'actions').invoke?.(id, key),
        };
    });
}

/**
 * @param {unknown} daemon `detect`'s value
 * @param {Record<string, Adapter>} known
 * @returns {Adapter | null}
 */
function adapter_of(daemon, known) {
    return typeof daemon === 'string' ? (known[daemon] ?? null) : null;
}

/**
 * Copies the daemon and its adapter's count, DND and abilities into the feed's, until the feed
 * stops; they stay pending until the daemon is known and has given each. Each effect reads, then
 * yields, since a signal can't be set while the effect is tracked.
 *
 * @param {AsyncDerive} detected
 * @param {Record<string, Adapter>} known
 * @param {{ daemon: State<string | null>, count: State<number>, dnd: State<boolean>,
 *   can: State<Readonly<Can>> }} fields
 * @param {() => void} ready
 * @param {(adapter: Adapter | null) => void} on_adapter
 */
function follow_daemon(detected, known, fields, ready, on_adapter) {
    const adapter = () => {
        const d = detected.get();
        if (d === undefined) throw PENDING;
        return adapter_of(d, known);
    };
    effect(function* () {
        const d = detected.get();
        if (d === undefined) return;
        const a = adapter_of(d, known);
        yield;
        fields.daemon.set(d);
        on_adapter(a);
    });
    follow_field(fields.count, () => adapter()?.count.get() ?? 0);
    follow_field(fields.dnd, () => adapter()?.dnd.get() ?? false);
    follow_field(fields.can, () => adapter()?.can ?? NONE);
    // Ready once the count and DND have a value, so neither is settled to its init while one is on its way.
    effect(function* () {
        adapter()?.count.get();
        adapter()?.dnd.get();
        yield;
        ready();
    });
}

/**
 * @template T
 * @param {State<T>} field
 * @param {() => T} read throws PENDING until there is a value
 * @param {() => void} [ready] called after the first
 */
function follow_field(field, read, ready) {
    effect(function* () {
        const value = read();
        yield;
        field.set(value);
        ready?.();
    });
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
