// A notification daemon's control object for svc.notifications' D-Bus adapters (mako.js, dunst.js):
// a proxy made while the adapter is read, and calls on it that report their failure.

import { report } from '../../core/report.js';
import { AsyncDerive } from '../../reactive/async_derive.js';

/**
 * @typedef {import('./index.js').Bus} Bus
 * @typedef {import('./index.js').Proxy} Proxy
 */

/**
 * The proxy for `iface` at `path` of `name`, while read; pending until made.
 *
 * @param {Bus} bus
 * @param {string} name
 * @param {{ path: string, iface: string }} at
 * @returns {AsyncDerive<Proxy>}
 */
export function daemon_proxy(bus, name, at) {
    return new AsyncDerive(
        function* () {
            return /** @type {Proxy} */ (yield bus.proxy(name, at));
        },
        { linger: 0 },
    );
}

/**
 * Calls `method` on the proxy, reporting a failure; throws while there's none.
 *
 * @param {AsyncDerive<Proxy>} proxy
 * @param {string} method
 * @param {...unknown} args
 * @returns {Promise<unknown>} its answer; `undefined` on failure
 */
export function call_reported(proxy, method, ...args) {
    const p = proxy.peek();
    if (!p) throw new Error('notifications: unavailable');
    return p.call(method, ...args).catch((e) => report(e, `notifications: ${method}`));
}
