// `bar.tone` (widgets.md, "Common props"): the tone a value has reached, for the `tone` prop. It
// replaces `bar.levels` for colour: where `levels` gives exclusive classes for `class:`, `tone`
// gives one tone name, the most severe reached, and the `tone` prop turns it into `--tone`.
import { argument, check_options } from './arguments.js';
import { boolean, number, record_of, tone as tone_check } from './checks.js';
import { as_signal } from './signal.js';

const THRESHOLDS = record_of(
    number,
    'an object of numbers by tone, such as { warning: 70, danger: 90 }',
    tone_check,
);

/**
 * The tone a value has reached: the most severe tone whose threshold it has passed, or `null`
 * while the value is not a number or reaches none. `below` reads low-is-bad (`{ warning: 20,
 * danger: 10 }`); most severe is the highest threshold, or the lowest with `below`.
 *
 * @param {unknown} value a number, or a signal or function of one
 * @param {Record<string, number>} thresholds thresholds by tone name, such as `{ warning: 70 }`
 * @param {{ below?: boolean }} [opts]
 * @returns {import('./signal.js').Signal<string | null>}
 */
export function tone(value, thresholds, opts = {}) {
    argument('bar.tone', THRESHOLDS, thresholds, 'the thresholds');
    const { below = false } = check_options('bar.tone', { below: boolean }, opts);
    const reached = (/** @type {number} */ v, /** @type {number} */ t) => (below ? v <= t : v >= t);
    // Most severe first: the highest threshold, or the lowest with `below`.
    const order = Object.entries(thresholds).sort(([, a], [, b]) => (below ? a - b : b - a));
    return as_signal(value).map((/** @type {unknown} */ v) => {
        // A reading that doesn't apply reaches no tone: `null <= 10` is true in JS.
        if (typeof v !== 'number') return null;
        const hit = order.find(([, t]) => reached(v, t));
        return hit ? hit[0] : null;
    });
}
