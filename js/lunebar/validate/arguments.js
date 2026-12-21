// Checks on what public calls are given (api.md, "Conventions"): a bad argument throws at the
// caller's line, the message starting with the call's name (`bar.exec:`); unknown options are
// errors, with a suggestion. Failures of the work itself reject instead.

import { seconds } from '../core/duration.js';
import { call_site, error_at } from '../core/site.js';
import { a, did_you_mean, is_plain_object } from '../core/util.js';
import { Signal } from '../reactive/signal.js';
import { describe, duration } from './checks.js';

/** @typedef {import('./checks.js').Check} Check */

/**
 * An error at the caller's line: `api: message`.
 *
 * @param {string} api `'bar.exec'`
 * @param {string} message
 */
export function argument_error(api, message) {
    return error_at(call_site(), `${api}: ${message}`);
}

/**
 * `value`, if it passes `check`; else throws at the caller's line: `api: expected …, got …`, with
 * `name` before `expected` when given.
 *
 * @template T
 * @param {string} api
 * @param {Check} check
 * @param {T} value
 * @param {string} [name] which argument, when there are several: `'thresholds'`
 * @returns {T}
 */
export function argument(api, check, value, name) {
    const expected = check(value);
    if (!expected) return value;
    const message = name
        ? mismatch(name, expected, value)
        : `expected ${expected}, got ${describe(value)}`;
    throw argument_error(api, message);
}

/** @type {import('./checks.js').Check<Signal>} */
export const signal = (v) => (v instanceof Signal ? null : 'a signal');

/**
 * A function whose result is the value: not `async`, nor a generator, which would give a Promise
 * or an iterator.
 *
 * @type {Check}
 */
export const computation = (v) =>
    typeof v === 'function' && !WAITING.has(v.constructor.name)
        ? null
        : 'a function that returns the value (for work that waits, use bar.poll or bar.effect)';

/** Constructor names of the functions that don't return their result as it is. */
const WAITING = new Set(['AsyncFunction', 'GeneratorFunction', 'AsyncGeneratorFunction']);

/**
 * A duration above 0.
 *
 * @type {Check}
 */
export const interval = (v) => {
    const expected = duration(v);
    if (expected) return expected;
    // A duration, as that check just found.
    return seconds(/** @type {number | string} */ (v)) > 0 ? null : 'an interval above 0';
};

/**
 * `options` without the keys left `undefined`, checked: an object, of known keys only, each value
 * passing its check. Throws at `site`, naming `api` (`'w.label'`).
 *
 * @param {string} api
 * @param {Record<string, Check>} checks by option
 * @param {unknown} options
 * @param {import('../core/report.js').Site | null} [site] the caller's line by default
 * @returns {Record<string, any>}
 */
export function check_options(api, checks, options, site = call_site()) {
    if (!is_plain_object(options)) {
        throw error_at(site, `${api}: expected an object of options last, got ${a(options)}`);
    }
    const props = given(options);
    for (const [key, v] of Object.entries(props)) {
        if (!Object.hasOwn(checks, key)) {
            const hint = did_you_mean(key, Object.keys(checks));
            throw error_at(site, `${api}: '${key}' is not an option${hint}`);
        }
        const expected = checks[key](v);
        if (expected) throw error_at(site, `${api}: ${mismatch(`'${key}'`, expected, v)}`);
    }
    return props;
}

/**
 * `name: expected …, got …`.
 *
 * @param {string} name
 * @param {string} expected
 * @param {unknown} got
 */
export function mismatch(name, expected, got) {
    return `${name}: expected ${expected}, got ${describe(got)}`;
}

/**
 * The props that have a value: `undefined` counts as not given, so options can be passed on
 * (`{ visible: opts.visible }`).
 *
 * @param {Record<string, unknown>} props
 */
function given(props) {
    return Object.fromEntries(Object.entries(props).filter(([, v]) => v !== undefined));
}
