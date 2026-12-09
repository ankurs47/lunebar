// Prop descriptors: whether a prop may be reactive, and the check its values must pass
// (config.md: values are checked for type, static ones when the blueprint is made and reactive ones
// when they produce a value). The checks are in checks.js.
import { is_plain_object } from '../config.js';
import { Signal } from '../signal.js';

/**
 * @typedef {import('../checks.js').Check} Check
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
 * `'a b'`, `{ a: true, b: false }`, null or a list of them, as a list of class names.
 *
 * @param {unknown} v checked by `classes`
 * @returns {string[]}
 */
export function class_list(v) {
    if (v == null) return [];
    if (Array.isArray(v)) return v.flatMap(class_list);
    if (is_plain_object(v)) return Object.keys(v).filter((c) => v[c]);
    return String(v)
        .split(/\s+/)
        .filter((c) => c !== '');
}
