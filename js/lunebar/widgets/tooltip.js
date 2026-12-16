// The structured `tooltip` (widgets.md, "Tooltips"): `{ title, detail, hints }`, formatted the one
// way every widget shares: `Title · detail` on the first line, then what the clicks do,
// `Click to open mixer · middle-click to mute · scroll to adjust volume`. A plain string still works.

import { a, is_plain_object } from '../config.js';
import { Signal } from '../signal.js';

/** The hints, in the order they show, and how each is written. */
const HINTS = Object.freeze({
    click: 'click',
    middle_click: 'middle-click',
    right_click: 'right-click',
    scroll: 'scroll',
});

const KEYS = ['title', 'detail', 'hints'];

/**
 * Text, or a signal or function giving it; `null` or `''` leaves the part out.
 *
 * @typedef {string | number | null | undefined | Signal<string | number | null | undefined>
 *   | (() => string | number | null | undefined)} Part
 */

/**
 * @typedef {object} Structured
 * @property {Part} [title] what the widget shows, in words
 * @property {Part} [detail] more about it, after the title
 * @property {Partial<Record<keyof typeof HINTS, Part>>} [hints] what each input does, as the
 *   words after "to": `{ click: 'open mixer' }`
 */

/**
 * The `tooltip` prop's check: text, or a structured tooltip. Typed `object`, not `Structured`:
 * that union makes `w`'s whole type too complex for tsc (TS2590), as the closed sets do.
 *
 * @type {import('../checks.js').Check<string | number | null | object>}
 */
export const tooltip_check = (v) => {
    if (v == null || typeof v === 'string' || typeof v === 'number') return null;
    if (!is_plain_object(v)) return 'a string or { title, detail, hints }';
    const spec = /** @type {Record<string, unknown>} checked as plain */ (v);
    const unknown = Object.keys(spec).find((k) => !KEYS.includes(k));
    if (unknown) return `{ title, detail, hints }, not '${unknown}'`;
    const hints = spec.hints ?? {};
    if (!is_plain_object(hints)) return `'hints' as an object, not ${a(hints)}`;
    const wrong = Object.keys(/** @type {object} */ (hints)).find((k) => !Object.hasOwn(HINTS, k));
    return wrong ? `hints of ${Object.keys(HINTS).join(', ')}, not '${wrong}'` : null;
};

/**
 * `v` as the `tooltip` prop binds it: a structured tooltip, given or from a signal or function,
 * becomes its text; one of the wrong shape stays as it is, for the prop's check to report.
 *
 * @param {unknown} v
 * @returns {unknown}
 */
export function as_tooltip(v) {
    if (v instanceof Signal) return () => text_of(v.get());
    if (typeof v === 'function') return () => text_of(v());
    return is_plain_object(v) ? () => text_of(v) : v;
}

/**
 * `v`'s text when it is a well-formed structured tooltip, else `v`.
 *
 * @param {unknown} v
 */
function text_of(v) {
    if (!is_plain_object(v) || tooltip_check(v)) return v;
    return format_tooltip(/** @type {Structured} checked just now */ (v));
}

/**
 * A structured tooltip's text, reading its signals and functions, or null when it has none.
 *
 * @param {Structured} spec
 * @returns {string | null}
 */
export function format_tooltip(spec) {
    const head = [read(spec.title), read(spec.detail)].filter((s) => s !== null).join(' · ');
    const hints = hint_line(spec.hints ?? {});
    return [head, hints].filter((s) => s !== '').join('\n') || null;
}

/**
 * The hints as one line in `HINTS` order, the first capitalized.
 *
 * @param {NonNullable<Structured['hints']>} hints
 */
function hint_line(hints) {
    const keys = /** @type {(keyof typeof HINTS)[]} HINTS's own keys */ (Object.keys(HINTS));
    const parts = keys.flatMap((key) => {
        const what = read(hints[key]);
        const input = HINTS[key];
        return what === null ? [] : [`${input} to ${what}`];
    });
    const line = parts.join(' · ');
    return line.charAt(0).toUpperCase() + line.slice(1);
}

/**
 * A part's text, or null when it has none.
 *
 * @param {Part} part
 * @returns {string | null}
 */
function read(part) {
    const v = part instanceof Signal ? part.get() : typeof part === 'function' ? part() : part;
    return v == null || v === '' ? null : String(v);
}
