// `bar.check` (widgets.md, "Defining widgets"): the checks `w.define` takes for its content and
// options. A check is `(value) => null | 'what was expected'`, so a user's own is a plain function.

import { is_plain_object } from '../core/util.js';
import { icon_check } from '../widgets/primitives/icon.js';
import { signal } from './arguments.js';
import * as checks from './checks.js';
import { describe } from './checks.js';

/**
 * @template [T=unknown]
 * @typedef {import('./checks.js').Check<T>} Check
 */

/**
 * A list whose every item passes `item`.
 *
 * @template T
 * @param {Check<T>} item
 * @returns {Check<T[]>}
 */
function list_of(item) {
    return (v) => {
        if (!Array.isArray(v)) return 'a list';
        for (const [i, value] of v.entries()) {
            const expected = item(value);
            if (expected) return `a list whose item ${i} is ${expected}, not ${describe(value)}`;
        }
        return null;
    };
}

/**
 * A plain object whose every value passes `item`.
 *
 * @template T
 * @param {Check<T>} item
 * @returns {Check<Record<string, T>>}
 */
function record_of(item) {
    return (v) => {
        if (!is_plain_object(v)) return 'an object';
        for (const [key, value] of Object.entries(v)) {
            const expected = item(value);
            if (expected) return `an object whose '${key}' is ${expected}, not ${describe(value)}`;
        }
        return null;
    };
}

/**
 * `null`, `undefined` or what passes `check`.
 *
 * @template T
 * @param {Check<T>} check
 * @returns {Check<T | null | undefined>}
 */
function optional(check) {
    return (v) => {
        if (v == null) return null;
        const expected = check(v);
        return expected && `${expected}, or null`;
    };
}

/** The check vocabulary. */
export const check = Object.freeze({
    any: checks.any,
    number: checks.number,
    positive: checks.positive,
    positive_duration: checks.positive_duration,
    boolean: checks.boolean,
    string: checks.string,
    callback: checks.callback,
    command: checks.command,
    icon: icon_check,
    signal,
    one_of: checks.one_of,
    list_of,
    record_of,
    optional,
});
