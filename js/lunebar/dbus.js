// `bar.dbus` (api.md, "D-Bus"): proxies, name watches and ObjectManager trees on the system or
// session bus, each closed with the owner it was made under. The host introspects an object on
// its first call, so calls take plain values; D-Bus values cross as JSON text. A proxy never
// starts a daemon: its properties are empty while the name has no owner.
import { abortable } from './abortable.js';
import { callback, forget, host, call as host_call, host_error } from './host.js';
import { current_owner, Owner } from './owner.js';
import { pick_error } from './pick.js';
import { report } from './report.js';
import { Derive, State } from './signal.js';
import { call } from './task.js';

/**
 * Opens a host handle under `owner`: `start(token, callback)` asks the host, and the Promise
 * resolves with the `ok` payload. Later events go to `on_event`; the handle is freed with `owner`.
 *
 * @param {Owner} owner
 * @param {(token: number, callback: number) => void} start
 * @param {(kind: string, payload: any) => void} on_event
 * @returns {Promise<any>}
 */
function open(owner, start, on_event) {
    let handle = 0;
    /** @type {{ resolve: (v: any) => void, reject: (e: Error) => void } | null} */
    let settle = null;
    const id = callback((kind, payload) => {
        if (kind === 'ok') {
            handle = payload.open;
            settle?.resolve(payload);
        } else if (kind === 'err') {
            forget(id);
            settle?.reject(host_error(payload));
        } else on_event(kind, payload);
    });
    owner.on_cleanup(() => {
        forget(id);
        if (handle) host.free(handle);
    });
    return abortable(
        (token) =>
            new Promise((resolve, reject) => {
                settle = { resolve, reject };
                start(token, id);
            }),
        owner,
    );
}

/**
 * A failure of something that keeps running without being awaited, logged unless its owner went.
 *
 * @param {string} what
 */
function log_failure(what) {
    /** @param {unknown} e */
    return (e) => {
        if (!(e instanceof Error && e.name === 'AbortError')) report(e, what);
    };
}

/** `p.prop(name)`: the property's value, kept current; `null` while it has none. */
class Prop extends Derive {
    /**
     * @param {DBusProxy} proxy
     * @param {string} name
     */
    constructor(proxy, name) {
        super(() => proxy.properties.get()[name] ?? null);
        this.proxy = proxy;
        this.name = name;
    }

    /**
     * Sets a writable property; the new value shows once the daemon announces it.
     *
     * @param {unknown} value
     * @returns {Promise<void>}
     */
    set(value) {
        const args = [this.proxy.id, this.name, JSON.stringify(value)];
        return abortable((token) => host_call('dbus_set', ...args, token), current_owner());
    }
}

/** What `bus.proxy` resolves with. */
class DBusProxy {
    /** Every property by name, all at once. */
    properties = new State({});
    /** @type {Map<string, Prop>} */
    props = new Map();
    /** @type {Map<string, Set<{ fn: Function, owner: Owner }>>} */
    handlers = new Map();
    id = 0;

    /** @param {string} name */
    prop(name) {
        const prop = this.props.get(name) ?? new Prop(this, name);
        this.props.set(name, prop);
        return prop;
    }

    /**
     * Calls `method`: its value, a list when it answers several, `undefined` for none.
     *
     * @param {string} method
     * @param {...unknown} args
     * @returns {Promise<any>}
     */
    call(method, ...args) {
        const sent = [this.id, method, JSON.stringify(args)];
        return abortable((token) => host_call('dbus_call', ...sent, token), current_owner()).then(
            (/** @type {string} */ text) => {
                const values = JSON.parse(text);
                return values.length > 1 ? values : values[0];
            },
        );
    }

    /**
     * `fn(...args)` on each `signal`, until the current owner is disposed.
     *
     * @param {string} signal
     * @param {(...args: any[]) => unknown} fn may be a generator
     */
    on(signal, fn) {
        const entry = { fn, owner: current_owner() };
        const set = this.handlers.get(signal) ?? new Set();
        this.handlers.set(signal, set);
        set.add(entry);
        entry.owner.on_cleanup(() => set.delete(entry));
    }

    /**
     * @param {string} kind
     * @param {string} text JSON
     */
    event(kind, text) {
        if (kind === 'properties') this.properties.set(JSON.parse(text));
        else if (kind === 'signal') {
            const [name, args] = JSON.parse(text);
            for (const { fn, owner } of this.handlers.get(name) ?? []) {
                call(owner, `the ${name} handler`, fn, ...args);
            }
        }
    }
}

class Bus {
    /** @param {'system' | 'session'} kind */
    constructor(kind) {
        this.kind = kind;
    }

    /**
     * A proxy for `iface` at `path` of `name`; both default from `name`
     * (`org.freedesktop.UPower` → `/org/freedesktop/UPower`).
     *
     * @param {string} name
     * @param {{ path?: string, iface?: string }} [opts]
     * @returns {Promise<DBusProxy>}
     */
    proxy(name, { path = `/${name.replaceAll('.', '/')}`, iface = name } = {}) {
        const proxy = new DBusProxy();
        const start = (/** @type {number} */ token, /** @type {number} */ id) =>
            host.dbus_proxy(this.kind, name, path, iface, token, id);
        return open(current_owner(), start, (kind, text) => proxy.event(kind, text)).then(
            (opened) => {
                proxy.id = opened.open;
                proxy.properties.set(JSON.parse(opened.properties));
                return proxy;
            },
        );
    }

    /**
     * Whether `name` has an owner, kept current; `false` until known.
     *
     * @param {string} name
     * @returns {State}
     */
    watch_name(name) {
        const owned = new State(false);
        const start = (/** @type {number} */ token, /** @type {number} */ id) =>
            host.dbus_watch_name(this.kind, name, token, id);
        open(current_owner(), start, (_, value) => owned.set(value)).catch(
            log_failure(`watching ${name}`),
        );
        return owned;
    }

    /**
     * The tree of the ObjectManager at `path` of `name`, kept current: `{ [path]: { [iface]:
     * { [property]: value } } }`, or what the jq program `pick` makes of it; `null` until known.
     * A pick that fails is reported, and the tree keeps its last value.
     *
     * @param {string} name
     * @param {string} path
     * @param {{ pick?: string }} [opts]
     * @returns {State}
     */
    objects(name, path, { pick } = {}) {
        const tree = new State(null);
        const start = (/** @type {number} */ token, /** @type {number} */ id) =>
            host.dbus_objects(this.kind, name, path, pick ?? null, token, id);
        const what = `objects of ${name}`;
        // A pick that doesn't compile is reported at the config line that passed it.
        const site = new Error();
        const on_event = (/** @type {string} */ kind, /** @type {any} */ payload) => {
            if (kind === 'tree') tree.set(JSON.parse(payload));
            else if (kind === 'failed') report(pick_error(host_error(payload), site), what);
        };
        open(current_owner(), start, on_event).catch(log_failure(what));
        return tree;
    }
}

/** `bar.dbus.system` and `bar.dbus.session`. */
export const dbus = { system: new Bus('system'), session: new Bus('session') };
