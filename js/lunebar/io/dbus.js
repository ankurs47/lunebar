// `bar.dbus` (api.md, "D-Bus"): proxies, name watches and ObjectManager trees on the system or
// session bus, each closed with the owner it was made under. The host introspects an object on
// its first call, so calls take plain values; D-Bus values cross as JSON text. A proxy never
// starts a daemon: its properties are empty while the name has no owner.

import { host_error, open, parse_json, request } from '../core/host.js';
import { report } from '../core/report.js';
import { current_owner, Owner } from '../reactive/owner.js';
import { Derive, State, WritableView } from '../reactive/signal.js';
import { call } from '../reactive/task.js';
import { argument, check_options } from '../validate/arguments.js';
import { callback, string } from '../validate/checks.js';
import { pick_error } from './pick.js';

/**
 * `p.prop(name)`: the property's value, kept current, `null` while it has none. `set` writes a
 * writable property; the new value shows once the daemon announces it.
 *
 * @param {DBusProxy} proxy
 * @param {string} name
 * @returns {WritableView<any, Promise<void>>}
 */
function prop_view(proxy, name) {
    const value = new Derive(() => proxy.properties.get()[name] ?? null);
    return new WritableView(value, (v) => {
        const text = JSON.stringify(v);
        return request(current_owner(), 'dbus_set', proxy.id, name, text).then(() => {});
    });
}

/** What `bus.proxy` resolves with. */
class DBusProxy {
    /**
     * Every property by name, all at once.
     *
     * @type {State<Record<string, unknown>>}
     */
    properties = new State({});
    /** @internal @type {Map<string, WritableView<any, Promise<void>>>} */
    props = new Map();
    /** @internal @type {Map<string, Set<{ fn: Function, owner: Owner }>>} */
    handlers = new Map();
    /** @internal */
    id = 0;

    /** @param {string} name */
    prop(name) {
        argument('proxy.prop', string, name, 'the property name');
        const prop = this.props.get(name) ?? prop_view(this, name);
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
        argument('proxy.call', string, method, 'the method');
        const sent = JSON.stringify(args);
        return request(current_owner(), 'dbus_call', this.id, method, sent).then((text) => {
            const values = parse_json(text);
            return values.length > 1 ? values : values[0];
        });
    }

    /**
     * `fn(...args)` on each `signal`, until the current owner is disposed.
     *
     * @param {string} signal
     * @param {(...args: any[]) => unknown} fn may be a generator
     */
    on(signal, fn) {
        argument('proxy.on', string, signal, 'the signal');
        argument('proxy.on', callback, fn, 'the handler');
        const entry = { fn, owner: current_owner() };
        const set = this.handlers.get(signal) ?? new Set();
        this.handlers.set(signal, set);
        set.add(entry);
        entry.owner.on_cleanup(() => set.delete(entry));
    }

    /** @internal @param {import('../generated/host_functions.js').Openings['dbus_proxy']['events']} event */
    event([kind, text]) {
        if (kind === 'properties') this.properties.set(parse_json(text));
        else {
            const [name, args] = parse_json(text);
            for (const { fn, owner } of this.handlers.get(name) ?? []) {
                call(owner, `the ${name} handler`, fn, ...args);
            }
        }
    }
}

class Bus {
    /** @internal @type {'system' | 'session'} */
    kind;

    /**
     * @internal
     * @param {'system' | 'session'} kind
     */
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
    proxy(name, opts = {}) {
        const api = `bar.dbus.${this.kind}.proxy`;
        argument(api, string, name, 'the bus name');
        const given = check_options(api, { path: string, iface: string }, opts);
        const { path = `/${name.replaceAll('.', '/')}`, iface = name } = given;
        const proxy = new DBusProxy();
        // Its first `properties` arrive before it's open.
        return open(current_owner(), 'dbus_proxy', [this.kind, name, path, iface], (...event) =>
            proxy.event(event),
        ).then((handle) => {
            proxy.id = handle.id;
            return proxy;
        });
    }

    /**
     * Whether `name` has an owner, kept current; `false` until known.
     *
     * @param {string} name
     * @returns {State}
     */
    watch_name(name) {
        argument(`bar.dbus.${this.kind}.watch_name`, string, name, 'the bus name');
        const owned = new State(false);
        open(current_owner(), 'dbus_watch_name', [this.kind, name], (_, value) =>
            owned.set(value),
        ).catch((e) => report(e, `watching ${name}`));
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
    objects(name, path, opts = {}) {
        const api = `bar.dbus.${this.kind}.objects`;
        argument(api, string, name, 'the bus name');
        argument(api, string, path, 'the object path');
        const { pick } = check_options(api, { pick: string }, opts);
        const tree = new State(/** @type {unknown} */ (null));
        const what = `objects of ${name}`;
        // A pick that doesn't compile is reported at the config line that passed it.
        const site = new Error();
        open(
            current_owner(),
            'dbus_objects',
            [this.kind, name, path, pick ?? null],
            (kind, payload) => {
                if (kind === 'tree') tree.set(parse_json(payload));
                else report(pick_error(host_error(payload), site), what);
            },
        ).catch((e) => report(e, what));
        return tree;
    }
}

/** `bar.dbus.system` and `bar.dbus.session`. */
export const dbus = Object.freeze({
    system: Object.freeze(new Bus('system')),
    session: Object.freeze(new Bus('session')),
});
