// Blueprints (api.md, "Widget syntax"): what `w.*` returns, a frozen description of a widget that
// is built into GTK widgets on each mount. Making one checks its options, so a misspelt option is
// an error at the user's line rather than doing nothing.

import { describe } from '../checks.js';
import { a, did_you_mean, is_plain_object } from '../config.js';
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
    const api = `w.${primitive.type}`;
    const checks = prop_checks(primitive);
    return (...args) => {
        const site = call_site();
        const [options, children] = split_arguments(primitive, args, site);
        const props = check_options(api, checks, options, site);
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
    /** @type {Record<string, unknown>} check_options drops what's left `undefined` */
    const props = { ...options };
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
 * `options` without the keys left `undefined`, checked: an object, of known keys only, each value
 * passing its check. Throws at `site`, naming `api` (`'w.label'`).
 *
 * @param {string} api
 * @param {Record<string, import('../checks.js').Check>} checks by option
 * @param {unknown} options
 * @param {import('./site.js').Site | null} site
 * @returns {Record<string, unknown>}
 */
export function check_options(api, checks, options, site) {
    if (!is_plain_object(options)) {
        throw error_at(site, `${api}: expected an object of options last, got ${a(options)}`);
    }
    const props = given(options);
    for (const [key, v] of Object.entries(props)) {
        if (!Object.hasOwn(checks, key)) {
            const hint = did_you_mean(key, Object.keys(checks));
            throw error_at(site, `${api}: '${key}' is not an option${hint}`);
        }
        const expected = checks[key](v);
        if (expected) throw error_at(site, mismatch(api, key, expected, v));
    }
    return props;
}

/**
 * Each prop's check as `define` applies it: a reactive prop's signal or function passes, its
 * values are checked as they come.
 *
 * @param {Primitive} primitive
 * @returns {Record<string, import('../checks.js').Check>}
 */
function prop_checks(primitive) {
    return Object.fromEntries(
        Object.entries(primitive.props).map(([key, prop]) => [
            key,
            (/** @type {unknown} */ v) => (prop.reactive && is_dynamic(v) ? null : prop.check(v)),
        ]),
    );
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
    const { children: flat, bad } = flat_children(children);
    if (bad) {
        throw error_at(
            site,
            `w.${primitive.type}: children[${bad.index}]: expected a widget, text, a signal or a function, got ${a(bad.value)}`,
        );
    }
    return flat;
}

/**
 * `list` flattened, with `null`, `undefined` and booleans dropped: its children, and the first
 * thing in it that isn't one, with its index among them.
 *
 * @param {unknown[]} list
 * @returns {{ children: Child[], bad: { index: number, value: unknown } | null }}
 */
export function flat_children(list) {
    const flat = /** @type {unknown[]} */ (list.flat(Infinity)).filter(
        (c) => c != null && typeof c !== 'boolean',
    );
    const index = flat.findIndex((c) => !is_child(c));
    const bad = index < 0 ? null : { index, value: flat[index] };
    return { children: /** @type {Child[]} */ (flat.filter(is_child)), bad };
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
 * @param {string} api `'w.label'`
 * @param {string} key
 * @param {string} expected
 * @param {unknown} got
 */
export function mismatch(api, key, expected, got) {
    return `${api}: '${key}': expected ${expected}, got ${describe(got)}`;
}
