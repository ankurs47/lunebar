// Value checks shared by widget props and config validation (config.md: values are checked for
// type). A check returns what was expected, or null when the value passes; `expect` turns that
// into a ConfigError at a config path.
import { a, ConfigError, is_plain_object } from './config.js';
import { Signal } from './signal.js';
import { seconds } from './time.js';

/**
 * @template [T=unknown]
 * @typedef {((value: unknown) => string | null) & { readonly passes?: T }} Check What a value must
 *   be, else what was expected. `T` is what passes, for the types only: widget signatures are
 *   derived from their options' checks (blueprint.js), so a check that leaves it out makes its
 *   option `unknown`.
 */

/**
 * Class names: `'a b'`, an object of conditions by class, or nothing.
 *
 * @typedef {string | Record<string, unknown> | null | undefined} ClassNames
 */

/** @type {Check} */
export const any = () => null;

/** @type {Check<string | number | null>} */
export const text = (v) =>
    v == null || typeof v === 'string' || typeof v === 'number' ? null : 'a string';

/** @type {Check<number>} */
export const number = (v) => (typeof v === 'number' ? null : 'a number');

/** @type {Check<number>} */
export const positive = (v) =>
    typeof v === 'number' && Number.isFinite(v) && v > 0 ? null : 'a number above 0';

/** @type {Check<number | null | undefined>} */
export const optional_number = (v) => (v == null || typeof v === 'number' ? null : 'a number');

/** @type {Check<string>} */
export const string = (v) => (typeof v === 'string' ? null : 'a string');

/**
 * A list whose every item passes `item`.
 *
 * @template T
 * @param {Check<T>} item
 * @param {string} expected what the list is, for the message
 * @returns {Check<T[]>}
 */
export function list_of(item, expected) {
    return (v) => (Array.isArray(v) && v.every((i) => item(i) === null) ? null : expected);
}

/**
 * A plain object whose every value passes `item`, and every key `key`.
 *
 * @template T
 * @param {Check<T>} item
 * @param {string} expected what the object is, for the message
 * @param {Check} [key]
 * @returns {Check<Record<string, T>>}
 */
export function record_of(item, expected, key = any) {
    return (v) =>
        is_plain_object(v) &&
        Object.entries(v).every(([k, i]) => key(k) === null && item(i) === null)
            ? null
            : expected;
}

export const numbers = list_of(optional_number, 'a list of numbers');

export const strings = list_of(string, 'a list of strings');

/** Environment variables, headers and the like. */
export const string_record = record_of(string, 'an object of strings');

/** @type {Check<number | string>} */
export const duration = (v) => {
    if (typeof v !== 'number' && typeof v !== 'string') return "seconds, or a string like '200ms'";
    try {
        seconds(v);
        return null;
    } catch {
        return "seconds, or a string like '200ms'";
    }
};

/** A duration that waits: `0` or `'0s'` would spin a poll. @type {Check<number | string>} */
export const positive_duration = (v) => {
    const wrong = duration(v);
    if (wrong) return wrong;
    const s = seconds(/** @type {number | string} */ (v));
    return Number.isFinite(s) && s > 0 ? null : 'a duration above 0';
};

/** @type {Check<'horizontal' | 'vertical'>} */
export const orientation = (v) =>
    v === 'horizontal' || v === 'vertical' ? null : "'horizontal' or 'vertical'";

/** @type {Check<boolean>} */
export const boolean = (v) => (typeof v === 'boolean' ? null : 'true or false');

/** @type {Check<(...args: any[]) => unknown>} */
export const callback = (v) => (typeof v === 'function' ? null : 'a function');

/**
 * A command: a non-empty list of strings, run without a shell.
 *
 * @param {unknown} v
 * @returns {v is string[]}
 */
export function is_command(v) {
    return Array.isArray(v) && v.length > 0 && v.every((a) => typeof a === 'string');
}

/** @type {Check<string[]>} */
export const command = (v) => {
    if (is_command(v)) return null;
    const bad = Array.isArray(v) ? v.findIndex((a) => typeof a !== 'string') : -1;
    return bad < 0 ? "a command like ['foot']" : `a command of strings (item ${bad} isn't)`;
};

/**
 * A handler's command: a non-empty list of strings, signals and functions, read when it runs
 * (`['xdg-open', q.url]`).
 *
 * @param {unknown} v
 * @returns {v is unknown[]}
 */
export function is_live_command(v) {
    const part = (/** @type {unknown} */ a) =>
        typeof a === 'string' || typeof a === 'function' || a instanceof Signal;
    return Array.isArray(v) && v.length > 0 && v.every(part);
}

/** @type {Check<((...args: any[]) => unknown) | (string | Signal | (() => unknown))[]>} */
export const handler = (v) =>
    typeof v === 'function' || is_live_command(v) ? null : "a function, or a command like ['foot']";

/** @type {Check<string>} */
export const name = (v) =>
    typeof v === 'string' && /^[A-Za-z_][\w-]*$/.test(v)
        ? null
        : 'a name of letters, digits, _ and -';

/**
 * Classes, `'a b'` or `{ a: on }`, or a list of them; with `part`, a list may also hold what
 * `part` passes (a widget's signals and functions).
 *
 * @param {(v: unknown) => boolean} [part]
 * @returns {Check<ClassNames | (ClassNames | Signal | (() => unknown))[]>}
 */
export function classes_of(part = () => false) {
    const one = (/** @type {unknown} */ v) =>
        v == null || typeof v === 'string' || is_plain_object(v);
    return (v) =>
        one(v) || (Array.isArray(v) && v.every((p) => one(p) || part(p)))
            ? null
            : "class names ('a b'), an object of conditions by class, or a list of them";
}

export const classes = classes_of();

/**
 * @template {string} C
 * @param {...C} choices
 * @returns {Check<C>}
 */
export function one_of(...choices) {
    const expected = `one of ${choices.map((c) => `'${c}'`).join(', ')}`;
    /** @type {readonly string[]} */
    const names = choices;
    return (v) => (typeof v === 'string' && names.includes(v) ? null : expected);
}

/** The tones a `tone` prop and `bar.tone` take (widgets.md): hue, apart from loudness. */
export const TONES = /** @type {const} */ ([
    'neutral',
    'accent',
    'info',
    'success',
    'warning',
    'danger',
]);

/** @type {Check<(typeof TONES)[number]>} */
export const tone = one_of(...TONES);

/**
 * `value`, if it passes `check`; else a ConfigError: `path: expected …, got …`.
 *
 * @template T
 * @param {Check} check
 * @param {T} value
 * @param {string} path
 * @returns {T}
 */
export function expect(check, value, path) {
    const expected = check(value);
    if (expected) throw new ConfigError(`${path}: expected ${expected}, got ${describe(value)}`);
    return value;
}

/**
 * A value as messages show it: strings quoted, numbers and booleans as they are, others by kind.
 *
 * @param {unknown} v
 */
export function describe(v) {
    if (typeof v === 'string') return `the string ${JSON.stringify(v)}`;
    if (typeof v === 'number' || typeof v === 'boolean') return String(v);
    return a(v);
}
