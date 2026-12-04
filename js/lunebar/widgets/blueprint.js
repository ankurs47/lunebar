// Blueprints (api.md, "Widget syntax"): what `w.*` returns, a frozen description of a widget that
// is built into GTK widgets on each mount. Making one checks its options, so a misspelt option is
// an error at the user's line rather than doing nothing.
import { a, closest, is_plain_object } from '../config.js';
import { Signal } from '../signal.js';
import { is_dynamic } from './props.js';
import { call_site, error_at } from './site.js';

/**
 * How a primitive is made and built.
 *
 * @typedef {object} Primitive
 * @property {string} type `'label'`, as in `w.label`
 * @property {Record<string, import('./props.js').Prop>} props its options, common ones included
 * @property {string | null} main the option a lone non-object argument sets (`w.label('text')`)
 * @property {'many' | 'one' | 'none'} children how many children it takes
 * @property {(bp: Blueprint, mount: import('./mount.js').Mount) => any} build makes its GTK
 *   widget, or for a structure primitive (`w.each`) fills a range
 * @property {boolean} [structure] it inserts children into its parent instead of being a widget
 */

/**
 * A child as given in a children array: a blueprint, text or a signal of it (a label), or a
 * component function.
 *
 * @typedef {Blueprint | string | number | Signal | ((ctx: object) => unknown)} Child
 */

export class Blueprint {
    /**
     * @param {Primitive} primitive
     * @param {Record<string, unknown>} props
     * @param {Child[]} children
     * @param {import('./site.js').Site | null} site
     */
    constructor(primitive, props, children, site) {
        this.primitive = primitive;
        this.props = Object.freeze(props);
        this.children = Object.freeze(children);
        this.site = site;
        Object.freeze(this);
    }
}

/**
 * The `w.<type>(props, children)` function for `primitive`.
 *
 * @param {Primitive} primitive
 * @returns {(props?: unknown, children?: unknown) => Blueprint}
 */
export function define(primitive) {
    return (first, second) => {
        const site = call_site();
        const [props, children] = split_arguments(primitive, first, second, site);
        check_props(primitive, props, site);
        return new Blueprint(primitive, props, flatten(primitive, children, site), site);
    };
}

/**
 * `(props, children)`, `(children)` or `(main value)`, as props and a list of children.
 *
 * @param {Primitive} primitive
 * @param {unknown} first
 * @param {unknown} second
 * @param {import('./site.js').Site | null} site
 * @returns {[Record<string, unknown>, unknown[]]}
 */
function split_arguments(primitive, first, second, site) {
    const children = second === undefined ? [] : [second];
    if (first === undefined || is_plain_object(first)) return [given(first ?? {}), children];
    if (Array.isArray(first) && primitive.children !== 'none') return [{}, [first]];
    if (primitive.main && second === undefined) return [{ [primitive.main]: first }, []];
    throw error_at(site, `w.${primitive.type}: expected an object of options, got ${a(first)}`);
}

/**
 * The props that have a value: `undefined` counts as not given, so options can be passed on
 * (`{ visible: opts.visible }`).
 *
 * @param {Record<string, unknown>} props
 */
function given(props) {
    return Object.fromEntries(Object.entries(props).filter(([, v]) => v !== undefined));
}

/**
 * @param {Primitive} primitive
 * @param {Record<string, unknown>} props
 * @param {import('./site.js').Site | null} site
 */
function check_props(primitive, props, site) {
    const known = Object.keys(primitive.props);
    for (const [key, v] of Object.entries(props)) {
        const prop = primitive.props[key];
        if (!prop) {
            const near = closest(key, known);
            const hint = near ? ` (did you mean '${near}'?)` : '';
            throw error_at(site, `w.${primitive.type}: '${key}' is not an option${hint}`);
        }
        const expected = prop.reactive && is_dynamic(v) ? null : prop.check(v);
        if (expected) throw error_at(site, mismatch(primitive, key, expected, v));
    }
}

/**
 * The children flattened, with `null`, `undefined` and booleans dropped, each checked.
 *
 * @param {Primitive} primitive
 * @param {unknown[]} children
 * @param {import('./site.js').Site | null} site
 * @returns {Child[]}
 */
function flatten(primitive, children, site) {
    const flat = /** @type {unknown[]} */ (children.flat(Infinity)).filter(
        (c) => c != null && typeof c !== 'boolean',
    );
    if (primitive.children === 'none' && flat.length > 0) {
        throw error_at(site, `w.${primitive.type}: takes no children`);
    }
    if (primitive.children === 'one' && flat.length > 1) {
        throw error_at(site, `w.${primitive.type}: takes one child, got ${flat.length}`);
    }
    const bad = flat.findIndex((c) => !is_child(c));
    if (bad >= 0) {
        throw error_at(
            site,
            `w.${primitive.type}: children[${bad}]: expected a widget, text, a signal or a function, got ${a(flat[bad])}`,
        );
    }
    return /** @type {Child[]} */ (flat);
}

/** @param {unknown} c */
export function is_child(c) {
    return (
        c instanceof Blueprint ||
        c instanceof Signal ||
        typeof c === 'string' ||
        typeof c === 'number' ||
        typeof c === 'function'
    );
}

/**
 * @param {Primitive} primitive
 * @param {string} key
 * @param {string} expected
 * @param {unknown} got
 */
export function mismatch(primitive, key, expected, got) {
    return `w.${primitive.type}: '${key}': expected ${expected}, got ${describe(got)}`;
}

/** @param {unknown} v */
function describe(v) {
    if (typeof v === 'string') return `the string ${JSON.stringify(v)}`;
    if (typeof v === 'number' || typeof v === 'boolean') return String(v);
    return a(v);
}
