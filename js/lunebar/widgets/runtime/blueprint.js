// Blueprints (api.md, "Widget syntax"): what `w.*` returns, a frozen description of a widget that
// is built into GTK widgets on each mount. Making one checks its options, so a misspelt option is
// an error at the user's line rather than doing nothing.

import { call_site, error_at } from '../../core/site.js';
import { a, is_plain_object } from '../../core/util.js';
import { IconRef } from '../../icons/icon.js';
import { Signal } from '../../reactive/signal.js';
import { check_options } from '../../validate/arguments.js';
import { passes } from './props.js';

/**
 * @typedef {import('./props.js').Prop<any, boolean>} AnyProp
 */

/**
 * How a primitive is made and built. `C` and `P` are its content and props, for the type of the
 * function `define` makes.
 *
 * @template {readonly string[]} [C=readonly string[]]
 * @template {Record<string, AnyProp>} [P=Record<string, AnyProp>]
 * @typedef {object} Primitive
 * @property {string} type `'label'`, as in `w.label`
 * @property {P} props its options, common ones included
 * @property {C} content what the arguments before the options set, in order; `children` is the
 *   children: `w.label(text, options)`, `w.row(children, options)`, `w.each(items, row)`
 * @property {(bp: Blueprint, mount: import('./mount.js').Mount,
 *   range?: import('./range.js').Range) => any} build makes its GTK widget, or for a structure
 *   primitive (`w.each`) fills `range`
 * @property {boolean} [structure] it inserts children into its parent instead of being a widget
 * @property {string[]} [required] the content that must be given: `w.stack`'s pages
 * @property {(props: Record<string, unknown>) => string | null} [check] what the props together
 *   must be, else what's wrong: an input with nothing to set
 */

/**
 * A child as given in a children array: a blueprint, text or a signal of it (a label), a
 * `bar.icon` reference (an icon), or a component function.
 *
 * @typedef {Blueprint | string | number | Signal | IconRef
 *   | ((ctx: import('./mount.js').Context) => unknown)} Child
 */

/**
 * Children as a widget takes them: a child, or a list of children and lists, where `null`,
 * `undefined` and booleans are dropped (`cond && w.label(...)`).
 *
 * @typedef {Child | null | undefined | boolean | readonly Children[]} Children
 */

export class Blueprint {
    // biome-ignore lint/correctness/noUnusedPrivateClassMembers: in types/lunebar.d.ts, where every other member is stripped, it keeps the type nominal
    #brand = true;
    /** @internal @type {Primitive} */
    primitive;
    /** @internal @type {Readonly<Record<string, unknown>>} */
    props;
    /** @internal @type {readonly Child[]} */
    children;
    /** @internal @type {import('../../core/site.js').Site | null} */
    site;
    /** @internal @type {readonly unknown[]} a `w.define` widget's content arguments */
    content;
    /** @internal @type {unknown} what a `w.define` widget's `setup` returned */
    shared;

    /**
     * @internal
     * @param {Primitive} primitive
     * @param {Record<string, unknown>} props
     * @param {readonly Child[]} children
     * @param {import('../../core/site.js').Site | null} site
     * @param {{ content?: readonly unknown[], shared?: unknown }} [made] what `w.define` keeps
     */
    constructor(primitive, props, children, site, { content = [], shared } = {}) {
        this.primitive = primitive;
        this.props = Object.freeze(props);
        this.children = Object.freeze(children);
        this.site = site;
        this.content = Object.freeze(content);
        this.shared = shared;
        Object.freeze(this);
    }

    /**
     * This blueprint with other props: the same primitive, children and what `w.define` kept.
     *
     * @internal
     * @param {Record<string, unknown>} props
     */
    with_props(props) {
        const { primitive, children, site, content, shared } = this;
        return new Blueprint(primitive, props, children, site, { content, shared });
    }
}

/**
 * A widget function's content arguments, in order: the children, or what each one's prop takes.
 *
 * @template {readonly string[]} C
 * @template {Record<string, AnyProp>} P
 * @typedef {{ [K in keyof C]?: C[K] extends 'children' ? Children
 *   : C[K] extends keyof P ? import('./props.js').Given<P[C[K]]> : unknown }} Content
 */

/**
 * A widget function's options: its props, less those its content sets.
 *
 * @template {Record<string, AnyProp>} P
 * @template {readonly string[]} C
 * @typedef {{ [K in Exclude<keyof P, C[number]>]?: import('./props.js').Given<P[K]> }} Options
 */

/**
 * `w.<type>(content..., options)`.
 *
 * @template {readonly string[]} C
 * @template {Record<string, AnyProp>} P
 * @typedef {(...args: [...Content<C, P>, Options<P, C>?]) => Blueprint} WidgetFunction
 */

/**
 * The `w.<type>(...)` function for `primitive`, typed from its content and props.
 *
 * @template {readonly string[]} const C
 * @template {Record<string, AnyProp>} P
 * @param {Primitive<C, P>} primitive
 * @returns {WidgetFunction<C, P>}
 */
export function define(primitive) {
    const api = `w.${primitive.type}`;
    const checks = prop_checks(primitive.props);
    return (...args) => {
        const site = call_site();
        const [options, children] = split_arguments(primitive, args, site);
        const props = check_call(api, checks, options, site, primitive.check);
        return new Blueprint(primitive, props, flatten(primitive, children, site), site);
    };
}

/**
 * The options of one call checked against `checks`, as every widget function does it, throwing at
 * the caller's line: each prop's check (a reactive prop's signal or function passes, its values
 * are checked as they come), then that `tooltip` and `tooltip_markup` aren't both given, then what
 * `together` says of the props as a whole.
 *
 * @param {string} api `'w.label'`
 * @param {Record<string, import('../../validate/checks.js').Check>} checks from `prop_checks`, made once
 * @param {unknown} options
 * @param {import('../../core/site.js').Site | null} site
 * @param {(props: Record<string, unknown>) => string | null} [together]
 * @returns {Record<string, unknown>}
 */
export function check_call(api, checks, options, site, together) {
    const given = check_options(api, checks, options, site);
    if ('tooltip' in given && 'tooltip_markup' in given) {
        throw error_at(site, `${api}: 'tooltip' is plain text, 'tooltip_markup' markup: give one`);
    }
    const wrong = together?.(given);
    if (wrong) throw error_at(site, `${api}: ${wrong}`);
    return given;
}

/**
 * What each of `props` takes at a call, for `check_call`.
 *
 * @param {Record<string, import('./props.js').Prop>} props
 * @returns {Record<string, import('../../validate/checks.js').Check>}
 */
export function prop_checks(props) {
    return Object.fromEntries(
        Object.entries(props).map(([key, prop]) => [
            key,
            (/** @type {unknown} */ v) => passes(prop, v),
        ]),
    );
}

/**
 * `(content..., options)` as props and children: the content in order, then an optional object of
 * options, which can't repeat the content.
 *
 * @param {Primitive} primitive
 * @param {unknown[]} args
 * @param {import('../../core/site.js').Site | null} site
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
 * The children flattened, with `null`, `undefined` and booleans dropped, each checked.
 *
 * @param {Primitive} primitive
 * @param {unknown[]} children
 * @param {import('../../core/site.js').Site | null} site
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
