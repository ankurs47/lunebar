// A widget's dropdown as its `dropdown` prop holds it (dropdowns.md): `dd => ...`, or
// `w.dropdown(content, options)`, checked when the blueprint is made; and the placement decisions
// the anchor (anchor.js) takes on each open. Imports nothing that leads back to the primitives.

import { call_site, error_at } from '../../core/site.js';
import { a } from '../../core/util.js';
import { check_options } from '../../validate/arguments.js';
import { boolean, classes, one_of } from '../../validate/checks.js';
import { Blueprint } from './blueprint.js';

/** The mouse button numbers, by the `button` option's names; `none` opens only from handlers. */
export const BUTTONS = /** @type {const} */ ({ left: 1, middle: 2, right: 3, none: null });

/** Room kept between a capped dropdown and the output's far edge, in pixels. */
const EDGE_ROOM = 16;

/**
 * @typedef {object} Options
 * @property {'auto' | 'start' | 'center' | 'end'} align
 * @property {boolean} arrow
 * @property {string | Record<string, unknown> | null} class
 * @property {number | null} max_height null: the output's height
 * @property {keyof typeof BUTTONS} button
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
    // biome-ignore lint/correctness/noUnusedPrivateClassMembers: in types/lunebar.d.ts, where every other member is stripped, it keeps the type nominal
    #brand = true;
    /** @internal @type {Content} */
    content;
    /** @internal @type {Readonly<Options>} */
    options;

    /**
     * @internal
     * @param {Content} content
     * @param {Options} options
     */
    constructor(content, options) {
        this.content = content;
        this.options = Object.freeze(options);
        Object.freeze(this);
    }
}

/**
 * `w.dropdown(content, options)`: a value for the `dropdown` prop, not a widget.
 *
 * @param {Content | Blueprint} content a widget, or a function building it per open
 * @param {Partial<Options>} [options]
 */
export function dropdown(content, options = {}) {
    const site = call_site();
    if (typeof content !== 'function' && !(content instanceof Blueprint)) {
        throw error_at(site, `w.dropdown: expected ${EXPECTED}, got ${a(content)}`);
    }
    const given = check_options('w.dropdown', OPTIONS, options, site);
    return new DropdownSpec(as_content(content), { ...DEFAULTS, ...given });
}

const EXPECTED = 'a widget or a function that builds the content';

/**
 * Content as a function: a blueprint is built per open like any other, so it needs no wrapping.
 *
 * @param {Content | Blueprint} content
 * @returns {Content}
 */
function as_content(content) {
    return content instanceof Blueprint ? () => content : content;
}

/**
 * A `dropdown` prop's value as a spec: content alone has the default options; `false` and no
 * value are none.
 *
 * @param {unknown} v checked by `check_dropdown`
 * @returns {DropdownSpec | null}
 */
export function as_spec(v) {
    if (v instanceof DropdownSpec) return v;
    if (typeof v === 'function' || v instanceof Blueprint) {
        return new DropdownSpec(as_content(/** @type {Content | Blueprint} */ (v)), DEFAULTS);
    }
    return null;
}

/**
 * The `dropdown` prop's check: content, `w.dropdown(...)` or `false`.
 *
 * @type {import('../../validate/checks.js').Check<false | Blueprint | Content | DropdownSpec>}
 */
export const check_dropdown = (v) => {
    if (v === false || typeof v === 'function' || v instanceof Blueprint) return null;
    if (v instanceof DropdownSpec) return null;
    return `${EXPECTED}, w.dropdown(...) or false`;
};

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
