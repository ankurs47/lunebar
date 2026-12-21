// `bar.tone` (widgets.md, "Common props"): the tone a value has reached, for the `tone` prop. It
// replaces `bar.levels` for colour: where `levels` gives exclusive classes for `class:`, `tone`
// gives one tone name, the most severe reached, and the `tone` prop turns it into `--tone`.

import { threshold_signal } from '../reactive/threshold_signal.js';
import { number, record_of, tone as tone_check } from '../validate/checks.js';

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
 * @returns {import('../reactive/signal.js').Signal<string | null>}
 */
export function tone(value, thresholds, opts = {}) {
    return threshold_signal('bar.tone', THRESHOLDS, value, thresholds, opts);
}
