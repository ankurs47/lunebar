// Prop descriptors: whether a prop may be reactive, and the check its values must pass
// (config.md: values are checked for type, static ones when the blueprint is made and reactive ones
// when they produce a value).
import { is_plain_object } from '../config.js';
import { Signal } from '../signal.js';
import { seconds } from '../time.js';

/**
 * @typedef {(value: unknown) => string | null} Check returns what was expected, or null when the
 *   value passes
 *
 * @typedef {object} Prop
 * @property {Check} check
 * @property {boolean} reactive whether a signal or function is read for the value; otherwise a
 *   function is the value itself (a handler)
 */

/**
 * A prop that may be a value, a signal or a function re-run when what it reads changes.
 *
 * @param {Check} check
 * @returns {Prop}
 */
export function value(check) {
    return { check, reactive: true };
}

/**
 * A prop read once: a name, or a handler.
 *
 * @param {Check} check
 * @returns {Prop}
 */
export function fixed(check) {
    return { check, reactive: false };
}

/** @type {Check} */
export const any = () => null;

/** @type {Check} */
export const text = (v) =>
    v == null || typeof v === 'string' || typeof v === 'number' ? null : 'a string';

/** @type {Check} */
export const number = (v) => (typeof v === 'number' ? null : 'a number');

/** @type {Check} */
export const optional_number = (v) => (v == null || typeof v === 'number' ? null : 'a number');

/** @type {Check} */
export const numbers = (v) =>
    Array.isArray(v) && v.every((n) => n == null || typeof n === 'number')
        ? null
        : 'a list of numbers';

/** @type {Check} */
export const duration = (v) => {
    if (typeof v !== 'number' && typeof v !== 'string') return "seconds, or a string like '200ms'";
    try {
        seconds(v);
        return null;
    } catch {
        return "seconds, or a string like '200ms'";
    }
};

/** @type {Check} */
export const orientation = (v) =>
    v === 'horizontal' || v === 'vertical' ? null : "'horizontal' or 'vertical'";

/** @type {Check} */
export const boolean = (v) => (typeof v === 'boolean' ? null : 'true or false');

/** @type {Check} */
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

/** @type {Check} */
export const handler = (v) =>
    typeof v === 'function' || is_command(v) ? null : "a function, or a command like ['foot']";

/** @type {Check} */
export const name = (v) =>
    typeof v === 'string' && /^[A-Za-z_][\w-]*$/.test(v)
        ? null
        : 'a name of letters, digits, _ and -';

/** @type {Check} */
export const classes = (v) =>
    v == null || typeof v === 'string' || is_plain_object(v)
        ? null
        : "class names ('a b') or an object of conditions by class";

/**
 * @param {...string} choices
 * @returns {Check}
 */
export function one_of(...choices) {
    const expected = `one of ${choices.map((c) => `'${c}'`).join(', ')}`;
    return (v) => (typeof v === 'string' && choices.includes(v) ? null : expected);
}

/**
 * Whether a reactive prop's value has to be read: a signal, or a function.
 *
 * @param {unknown} v
 * @returns {v is Signal | (() => unknown)}
 */
export function is_dynamic(v) {
    return v instanceof Signal || typeof v === 'function';
}

/**
 * `'a b'`, `{ a: true, b: false }` or null, as a list of class names.
 *
 * @param {string | Record<string, unknown> | null | undefined} v
 * @returns {string[]}
 */
export function class_list(v) {
    if (v == null) return [];
    if (is_plain_object(v)) return Object.keys(v).filter((c) => v[c]);
    return v.split(/\s+/).filter((c) => c !== '');
}
