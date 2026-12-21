// `bar.levels` (api.md, "Reactivity"): threshold classes for `class:`. Levels are exclusive, so
// CSS styles `.critical` without undoing `.warning`.

import { threshold_signal } from '../reactive/threshold_signal.js';
import { number, record_of } from '../validate/checks.js';

const THRESHOLDS = record_of(number, 'an object of numbers by level, { warning: 70 }');

/**
 * A class object with one entry per level, true while `value` has reached that level and no more
 * severe one: at or above its threshold, or at or below with `below` (a battery running low).
 *
 * @param {unknown} value a number, or a signal or function of one
 * @param {Record<string, number>} thresholds such as `{ warning: 70, critical: 90 }`
 * @param {{ below?: boolean }} [opts]
 * @returns {Record<string, () => boolean>}
 */
export function levels(value, thresholds, opts = {}) {
    const current = threshold_signal('bar.levels', THRESHOLDS, value, thresholds, opts);
    return Object.fromEntries(
        Object.keys(thresholds).map((name) => [name, () => current.get() === name]),
    );
}
