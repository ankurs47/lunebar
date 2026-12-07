// A widget's dropdown as its `dropdown` prop holds it (dropdowns.md): `dd => ...`, or
// `w.dropdown(content, options)`, checked when the blueprint is made; and the placement decisions
// the anchor (anchor.js) takes on each open. Imports nothing that leads back to the primitives.
import { a, closest, is_plain_object } from '../config.js';
import { Blueprint } from './blueprint.js';
import { boolean, classes, one_of } from './props.js';
import { call_site, error_at } from './site.js';

/** The mouse button numbers, by the `button` option's names. */
export const BUTTONS = /** @type {const} */ ({ left: 1, middle: 2, right: 3 });

/** Room kept between a capped dropdown and the output's far edge, in pixels. */
const EDGE_ROOM = 16;

/**
 * @typedef {object} Options
 * @property {'auto' | 'start' | 'center' | 'end'} align
 * @property {boolean} arrow
 * @property {string | Record<string, unknown> | null} class
 * @property {number | null} max_height null: the output's height
 * @property {'left' | 'right' | 'middle'} button
 */

/** @type {Record<keyof Options, import('./props.js').Check>} */
const OPTIONS = {
    align: one_of('auto', 'start', 'center', 'end'),
    arrow: boolean,
    class: classes,
    max_height: (v) =>
        v === null || (typeof v === 'number' && v > 0)
            ? null
            : 'a number of pixels above 0, or null',
    button: one_of(...Object.keys(BUTTONS)),
};

/** @type {Options} */
const DEFAULTS = { align: 'auto', arrow: false, class: null, max_height: null, button: 'left' };

/**
 * What the content function is given: this dropdown, and the context a component gets.
 *
 * @typedef {{ close: () => void } & import('./mount.js').Context} Handle
 */

/** @typedef {(dd: Handle) => unknown} Content */

/** A dropdown as a widget's `dropdown` prop holds it: `w.dropdown(content, options)`. */
export class DropdownSpec {
    /**
     * @param {Content} content
     * @param {Options} options
     * @param {((anchor: Opener) => void) | null} [attach] given the anchor each time it's mounted:
     *   for built-ins that open their dropdown from another click (`with_opener`)
     */
    constructor(content, options, attach = null) {
        this.content = content;
        this.options = Object.freeze(options);
        this.attach = attach;
        Object.freeze(this);
    }
}

/** @typedef {{ open: () => void, close: () => void }} Opener */

/**
 * `spec` with `attach` called with its anchor on each mount. Not part of `w.dropdown`'s API.
 *
 * @param {DropdownSpec} spec
 * @param {(anchor: Opener) => void} attach
 */
export function with_opener(spec, attach) {
    return new DropdownSpec(spec.content, { ...spec.options }, attach);
}

/**
 * `w.dropdown(content, options)`: a value for the `dropdown` prop, not a widget.
 *
 * @param {Content} content
 * @param {Partial<Options>} [options]
 */
export function dropdown(content, options = {}) {
    const site = call_site();
    if (typeof content !== 'function') {
        const expected = expected_content(content);
        throw error_at(site, `w.dropdown: expected ${expected}, got ${a(content)}`);
    }
    if (!is_plain_object(options)) {
        throw error_at(site, `w.dropdown: expected an object of options last, got ${a(options)}`);
    }
    for (const [key, v] of Object.entries(options)) {
        if (!(key in OPTIONS)) {
            const near = closest(key, Object.keys(OPTIONS));
            const hint = near ? ` (did you mean '${near}'?)` : '';
            throw error_at(site, `w.dropdown: '${key}' is not an option${hint}`);
        }
        const expected = v === undefined ? null : OPTIONS[/** @type {keyof Options} */ (key)](v);
        if (expected) throw error_at(site, `w.dropdown: '${key}': expected ${expected}`);
    }
    const given = Object.fromEntries(Object.entries(options).filter(([, v]) => v !== undefined));
    return new DropdownSpec(content, { ...DEFAULTS, ...given });
}

/**
 * A `dropdown` prop's value as a spec: a bare function has the default options; `false` and no
 * value are none.
 *
 * @param {unknown} v checked by `check_dropdown`
 * @returns {DropdownSpec | null}
 */
export function as_spec(v) {
    if (v instanceof DropdownSpec) return v;
    if (typeof v === 'function') return new DropdownSpec(/** @type {Content} */ (v), DEFAULTS);
    return null;
}

/**
 * The `dropdown` prop's check: a content function, `w.dropdown(...)` or `false`.
 *
 * @param {unknown} v
 * @returns {string | null}
 */
export function check_dropdown(v) {
    if (v === false || typeof v === 'function' || v instanceof DropdownSpec) return null;
    return expected_content(v, ', w.dropdown(...) or false');
}

/**
 * What a content argument should have been, for "expected ..., got ...".
 *
 * @param {unknown} v
 * @param {string} [others] what else is accepted
 */
function expected_content(v, others = '') {
    if (v instanceof Blueprint) {
        return 'a function that builds the content, not a widget: wrap it, `dd => w.column(...)`';
    }
    return `a function that builds the content${others}`;
}

/**
 * `align: 'auto'` for an anchor centred at `center` on a window `width` wide: `start` in its left
 * third, `end` in its right third, `center` between.
 *
 * @param {number} center
 * @param {number} width
 * @returns {'start' | 'center' | 'end'}
 */
export function auto_align(center, width) {
    if (center < width / 3) return 'start';
    if (center > (width * 2) / 3) return 'end';
    return 'center';
}

/**
 * The height the content scrolls past: the output's height less the bar and some room, or
 * `max_height` when smaller; null when neither is known.
 *
 * @param {{ monitor_height: number | null, window_height: number } | null} geometry
 * @param {number | null} max_height
 * @returns {number | null}
 */
export function height_cap(geometry, max_height) {
    const monitor = geometry?.monitor_height ?? null;
    const room = geometry && monitor !== null ? monitor - geometry.window_height - EDGE_ROOM : null;
    if (room === null || room <= 0) return max_height;
    return max_height === null ? room : Math.min(room, max_height);
}
