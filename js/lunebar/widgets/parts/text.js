// What the parts share: a text argument's label, which hides while its text does (a signal child's
// rule: pending, `null`, `false` or `''`), and reading an argument that may be reactive.

import { as_signal, Signal } from '../../signal.js';
import { is_child } from '../blueprint.js';
import { label } from '../label.js';
import { is_dynamic } from '../props.js';

/** @type {import('../../checks.js').Check} */
export const child = (v) =>
    v == null || is_child(v) || Array.isArray(v) ? null : 'a widget, text, a signal or a function';

/**
 * What `w.label` takes as text.
 *
 * @typedef {import('../props.js').Given<import('../props.js').Prop<string | number | null, true>>}
 *   Text
 */

/**
 * A text argument as a label's text, and whether it shows: a plain value's at once, a signal's or
 * function's as it changes.
 *
 * @param {unknown} v passed by a part's `text` check
 * @returns {{ text: Text, shown: boolean | (() => boolean) }}
 */
export function text_of(v) {
    if (!is_dynamic(v)) {
        return { text: /** @type {Text} passed `text` */ (v), shown: !is_empty(v) };
    }
    const s = as_signal(v);
    return {
        text: () => {
            const t = s.get();
            return t === false ? null : t;
        },
        shown: () => !s.pending.get() && !is_empty(s.get()),
    };
}

/**
 * The label of a text argument with the class `cls`, hidden while the text is; none for no text.
 *
 * @param {unknown} v
 * @param {string | null | (string | import('../../signal.js').Signal | (() => unknown))[]} cls
 * @param {Record<string, unknown>} [options] more of the label's options
 */
export function text_label(v, cls, options = {}) {
    const { text, shown } = text_of(v);
    if (shown === false) return null;
    const visible = shown === true ? {} : { visible: shown };
    return label(text, { class: cls, xalign: 0, ...visible, ...options });
}

/**
 * `v`'s value now, tracked: a signal's, a function's result, or `v`.
 *
 * @param {unknown} v
 */
export function current(v) {
    if (v instanceof Signal) return v.get();
    return typeof v === 'function' ? v() : v;
}

/**
 * Whether `v` shows nothing as text: `null`, `false` or `''`; `0` shows.
 *
 * @param {unknown} v
 */
export function is_empty(v) {
    return v == null || v === false || v === '';
}
