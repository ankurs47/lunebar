// Prop descriptors: whether a prop may be reactive, and the check its values must pass
// (config.md: values are checked for type, static ones when the blueprint is made and reactive ones
// when they produce a value). The checks are in checks.js.
import { is_plain_object } from '../../core/util.js';
import { Signal } from '../../reactive/signal.js';

/**
 * @template [T=unknown]
 * @typedef {import('../../validate/checks.js').Check<T>} Check
 */

/**
 * A prop: its check, and whether a signal or function is read for its value. `T` is what its check
 * passes; `R` whether it's reactive, for the types `define` derives.
 *
 * @template [T=unknown]
 * @template {boolean} [R=boolean]
 * @typedef {object} Prop
 * @property {Check<T>} check
 * @property {R} reactive whether a signal or function is read for the value; otherwise a function
 *   is the value itself (a handler)
 */

/**
 * What a prop takes: a reactive one also a signal, or a function re-run when what it reads
 * changes.
 *
 * @template P
 * @typedef {P extends Prop<infer T, true> ? T | Signal<T> | (() => T)
 *   : P extends Prop<infer T, false> ? T : never} Given
 */

/**
 * A prop that may be a value, a signal or a function re-run when what it reads changes.
 *
 * @template T
 * @param {Check<T>} check
 * @returns {Prop<T, true>}
 */
export function value(check) {
    return { check, reactive: true };
}

/**
 * A prop read once: a name, or a handler.
 *
 * @template T
 * @param {Check<T>} check
 * @returns {Prop<T, false>}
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

/**
 * What `prop` expects of `v` at a call, or null: a reactive prop's signal or function passes, its
 * values checked as they come.
 *
 * @param {Prop} prop
 * @param {unknown} v
 */
export function passes(prop, v) {
    return prop.reactive && is_dynamic(v) ? null : prop.check(v);
}

/**
 * Whether `v` shows nothing as text: `null`, `false` or `''`; `0` shows.
 *
 * @param {unknown} v
 */
export function is_empty(v) {
    return v == null || v === false || v === '';
}
