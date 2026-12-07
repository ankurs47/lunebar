// Blueprints (api.md, "Widget syntax"): what `w.*` returns, a frozen description of a widget that
// is built into GTK widgets on each mount. Making one checks its options, so a misspelt option is
// an error at the user's line rather than doing nothing.
import { a, closest, is_plain_object } from '../config.js';
import { IconRef } from '../icons/icon.js';
import { Signal } from '../signal.js';
import { is_dynamic } from './props.js';
import { call_site, error_at } from './site.js';

/**
 * How a primitive is made and built.
 *
 * @typedef {object} Primitive
 * @property {string} type `'label'`, as in `w.label`
 * @property {Record<string, import('./props.js').Prop>} props its options, common ones included
 * @property {string[]} content what the arguments before the options set, in order; `children`
 *   is the children: `w.label(text, options)`, `w.row(children, options)`, `w.each(items, row)`
 * @property {(bp: Blueprint, mount: import('./mount.js').Mount,
 *   range?: import('./range.js').Range) => any} build makes its GTK widget, or for a structure
 *   primitive (`w.each`) fills `range`
 * @property {boolean} [structure] it inserts children into its parent instead of being a widget
 * @property {string[]} [required] the content that must be given: `w.stack`'s pages
 */

/**
 * A child as given in a children array: a blueprint, text or a signal of it (a label), a
 * `bar.icon` reference (an icon), or a component function.
 *
 * @typedef {Blueprint | string | number | Signal | IconRef
 *   | ((ctx: import('./mount.js').Context) => unknown)} Child
 */

export class Blueprint {
    /**
     * @param {Primitive} primitive
     * @param {Record<string, unknown>} props
     * @param {readonly Child[]} children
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
 * The `w.<type>(...)` function for `primitive`.
 *
 * @param {Primitive} primitive
 * @returns {(...args: unknown[]) => Blueprint}
 */
export function define(primitive) {
    return (...args) => {
        const site = call_site();
        const [props, children] = split_arguments(primitive, args, site);
        check_props(primitive, props, site);
        return new Blueprint(primitive, props, flatten(primitive, children, site), site);
    };
}

/**
 * `(content..., options)` as props and children: the content in order, then an optional object of
 * options, which can't repeat the content.
 *
 * @param {Primitive} primitive
 * @param {unknown[]} args
 * @param {import('./site.js').Site | null} site
 * @returns {[Record<string, unknown>, unknown[]]}
 */
function split_arguments(primitive, args, site) {
    const { type, content } = primitive;
    const usage = `w.${type}(${[...content, 'options'].join(', ')})`;
    if (args.length > content.length + 1) throw error_at(site, `${usage}: too many arguments`);
    const options = args[content.length] ?? {};
    if (!is_plain_object(options)) {
        throw error_at(site, `${usage}: expected an object of options last, got ${a(options)}`);
    }
    const repeated = content.find((name) => name in options);
    if (repeated) throw error_at(site, `${usage}: '${repeated}' goes first, not in the options`);
    const missing = (primitive.required ?? []).find((name) => args[content.indexOf(name)] == null);
    if (missing) throw error_at(site, `${usage}: '${missing}' is missing`);
    /** @type {Record<string, unknown>} */
    const props = given(options);
    let children = /** @type {unknown[]} */ ([]);
    content.forEach((name, i) => {
        if (name === 'children') children = args[i] === undefined ? [] : [args[i]];
        else if (args[i] !== undefined) props[name] = args[i];
    });
    return [props, children];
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
        c instanceof IconRef ||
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
