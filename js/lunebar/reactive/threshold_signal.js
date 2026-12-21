// The shared core of `bar.levels` and `bar.tone`: the most severe threshold a value has reached.
import { argument, check_options } from '../validate/arguments.js';
import { boolean } from '../validate/checks.js';
import { as_signal } from './signal.js';

/**
 * A signal of the name of the most severe threshold `value` has reached, or `null` while it is
 * not a number or reaches none. Most severe is the highest threshold, or the lowest with `below`
 * (low is bad: `{ warning: 20, danger: 10 }`).
 *
 * @param {string} who the public function, for errors: `bar.levels`
 * @param {import('../validate/checks.js').Check} check the check of `thresholds`
 * @param {unknown} value a number, or a signal or function of one
 * @param {Record<string, number>} thresholds
 * @param {{ below?: boolean }} opts
 * @returns {import('./signal.js').Signal<string | null>}
 */
export function threshold_signal(who, check, value, thresholds, opts) {
    argument(who, check, thresholds, 'the thresholds');
    const { below = false } = check_options(who, { below: boolean }, opts);
    const reached = (/** @type {number} */ v, /** @type {number} */ t) => (below ? v <= t : v >= t);
    const order = Object.entries(thresholds).sort(([, a], [, b]) => (below ? a - b : b - a));
    return as_signal(value).map((/** @type {unknown} */ v) => {
        // A reading that doesn't apply reaches nothing: `null <= 10` is true in JS.
        if (typeof v !== 'number') return null;
        const hit = order.find(([, t]) => reached(v, t));
        return hit ? hit[0] : null;
    });
}
