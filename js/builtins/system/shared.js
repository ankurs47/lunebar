// Helpers shared by `w.system` and its dropdown (`details.js`).
import { check } from '../../lunebar/api.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').SystemService} SystemService
 * @typedef {{ values: import('../../lunebar/reactive/signal.js').Signal<number[]> | (() => number[]),
 *   seconds?: number }} History
 */

/**
 * The CPU history's values: the `history` option's, else the service's.
 *
 * @param {History | undefined} history
 * @param {SystemService} s
 * @returns {() => number[]}
 */
export function history_values(history, s) {
    const values = history?.values;
    if (values === undefined) return () => s.cpu_history.get();
    return typeof values === 'function' ? values : () => values.get();
}

/**
 * The warning's message, or null; reading it subscribes the computation running now.
 *
 * @param {unknown} warning a string, null, or a signal or function of one
 * @returns {string | null}
 */
export function warning_text(warning) {
    let v = warning;
    if (typeof v === 'function') v = v();
    else if (check.signal(v) === null) v = /** @type {{ get(): unknown }} */ (v).get();
    return typeof v === 'string' && v !== '' ? v : null;
}
