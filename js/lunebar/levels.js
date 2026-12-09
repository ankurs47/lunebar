// `bar.levels` (api.md, "Reactivity"): threshold classes for `class:`. Levels are exclusive, so
// CSS styles `.critical` without undoing `.warning`.
import { check_options } from './arguments.js';
import { boolean } from './checks.js';
import { Signal } from './signal.js';

/**
 * A class object with one entry per level, true while `value` has reached that level and no more
 * severe one: at or above its threshold, or at or below with `below` (a battery running low).
 *
 * @param {Signal} value a signal of a number
 * @param {Record<string, number>} thresholds such as `{ warning: 70, critical: 90 }`
 * @param {{ below?: boolean }} [opts]
 * @returns {Record<string, () => boolean>}
 */
export function levels(value, thresholds, opts = {}) {
    const { below = false } = check_options('bar.levels', { below: boolean }, opts);
    const reached = (/** @type {number} */ v, /** @type {number} */ t) => (below ? v <= t : v >= t);
    // Most severe first: the highest threshold, or the lowest with `below`.
    const order = Object.entries(thresholds).sort(([, a], [, b]) => (below ? a - b : b - a));
    const current = value.map((/** @type {unknown} */ v) => {
        // An unknown reading (null, NaN) reaches no level: `null <= 10` is true in JS.
        if (typeof v !== 'number' || !Number.isFinite(v)) return null;
        const hit = order.find(([, t]) => reached(v, t));
        return hit ? hit[0] : null;
    });
    return Object.fromEntries(order.map(([name]) => [name, () => current.get() === name]));
}
