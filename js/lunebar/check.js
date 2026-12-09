// `bar.check` (widgets.md, "Defining widgets"): the checks `w.define` takes for its content and
// options. A check is `(value) => null | 'what was expected'`, so a user's own is a plain function.
import { signal } from './arguments.js';
import * as checks from './checks.js';
import { describe } from './checks.js';
import { is_plain_object } from './config.js';
import { icon_check } from './widgets/icon.js';

/** @typedef {import('./checks.js').Check} Check */

/**
 * A list whose every item passes `item`.
 *
 * @param {Check} item
 * @returns {Check}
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
 * @param {Check} item
 * @returns {Check}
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
 * @param {Check} check
 * @returns {Check}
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
