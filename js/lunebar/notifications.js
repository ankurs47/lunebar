// `svc.notifications` (services.md): the notification daemon's unread count and do-not-disturb.
// The freedesktop spec covers sending only, so the daemon owning `org.freedesktop.Notifications`
// is named by `GetServerInformation()` and picks an adapter (swaync.js); one without an adapter
// leaves the service unavailable. Written in JS; like every service it runs only while read.
import { AsyncDerive } from './async_derive.js';
import { dbus } from './dbus.js';
import { host } from './host.js';
import { root } from './owner.js';
import { Derive } from './signal.js';
import { source } from './source.js';
import { swaync } from './swaync.js';

/**
 * @typedef {import('./swaync.js').Adapter} Adapter
 * @typedef {(typeof dbus)['session']} Bus
 * @typedef {Awaited<ReturnType<Bus['proxy']>>} Proxy
 */

const BUS_NAME = 'org.freedesktop.Notifications';

/** Each daemon by the server name it gives `GetServerInformation()`. */
const SERVERS = /** @type {Record<string, string>} */ ({ SwayNotificationCenter: 'swaync' });

const NONE = Object.freeze({ panel: false, dnd: false });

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
function make({ bus = dbus.session, name = BUS_NAME, path, iface, adapters }) {
    const known = adapters ?? { swaync: swaync() };
    const daemon = detect(
        bus,
        name,
        { path: path ?? '/org/freedesktop/Notifications', iface: iface ?? BUS_NAME },
        known,
    );
    const adapter = new Derive(() => {
        const d = daemon.get();
        return typeof d === 'string' ? (known[d] ?? null) : null;
    });
    const now = () => adapter.peek() ?? null;
    return {
        available: new Derive(() => adapter.get() !== null),
        daemon,
        count: new Derive(() => adapter.get()?.count.get() ?? 0),
        dnd: new Dnd(
            () => adapter.get()?.dnd.get() ?? false,
            (on) => usable(now(), 'dnd').set_dnd(on),
        ),
        can: new Derive(() => adapter.get()?.can ?? NONE),
        toggle_panel: () => usable(now(), 'panel').toggle_panel(),
    };
}

/**
 * The adapter, if it can do `ability`; else throws.
 *
 * @param {Adapter | null} adapter
 * @param {'panel' | 'dnd'} ability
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
