// `w.define` (widgets.md, "Defining widgets"): a widget made of other widgets, with its content and
// options checked at the call as a primitive's are and the common props applied to what it renders.
// The parts (`w.header`, `w.facts`, ...) are written with it, and users share widgets with it.

import { argument_error, check_options, mismatch } from '../arguments.js';
import { any, callback, describe, list_of, name, record_of } from '../checks.js';
import { Derive, is_writable, Signal } from '../signal.js';
import { Blueprint, check_call, prop_checks } from './blueprint.js';
import { COMMON_PROPS } from './common_props.js';
import { fill } from './mount.js';
import { collapsing } from './parts/collapsing.js';
import { fixed, is_dynamic, passes, value } from './props.js';
import { call_site, error_at, report_at } from './site.js';

/**
 * @typedef {import('../checks.js').Check<any>} Check
 * @typedef {import('./mount.js').Context} Context
 * @typedef {import('./blueprint.js').Child} Child
 * @typedef {readonly (string | number)[]} Fixed
 */

/**
 * `C`, `O` and `F` are its content checks, option checks and fixed names, for the type of the
 * function `w.define` makes.
 *
 * @template {readonly Check[]} [C=readonly Check[]]
 * @template {Record<string, Check>} [O=Record<string, Check>]
 * @template {Fixed} [F=Fixed]
 * @typedef {object} Spec
 * @property {C} [content] the checks of the arguments before the options, in order
 * @property {O & Record<string, Check>} options the widget's own options (the record types an
 *   inline check's argument)
 * @property {F} [fixed] the options, by name, and content, by index, read as they are rather than
 *   as a signal or function: a callback, a child, a writable signal
 * @property {(content: any[], options: Record<string, any>) => unknown} [setup] called once per
 *   call, under the caller's owner, after the checks: what every mount of it shares (a poll)
 * @property {(content: any[], options: Record<string, any>, context: Context, shared: any)
 *   => Child | null} render called once per mount, under its owner, with what `setup` returned;
 *   returns the widget's one root, or null to build nothing (a capability it needs is missing)
 */

/**
 * A spec of Lunebar's own widgets, whose `render` also gets the mount when `Internal.mounted` asks
 * for it, to read `mount.dropdown`: `w.actions` closes its dropdown, `w.panel` caps its body at
 * its height. A user's `w.define` never gets it.
 *
 * @template {readonly Check[]} [C=readonly Check[]]
 * @template {Record<string, Check>} [O=Record<string, Check>]
 * @template {Fixed} [F=Fixed]
 * @typedef {Omit<Spec<C, O, F>, 'render'> & { render: (content: any[],
 *   options: Record<string, any>, context: Context, shared: any,
 *   mount?: import('./mount.js').Mount) => Child | null }} OwnSpec
 */

/**
 * What an argument takes: what its check passes, and unless it's fixed, a signal of that or a
 * function returning it.
 *
 * @template C
 * @template {boolean} Kept
 * @typedef {C extends import('../checks.js').Check<infer T>
 *   ? (Kept extends true ? T : T | import('../signal.js').Signal<T> | (() => T)) : never} Takes
 */

/**
 * @template {readonly Check[]} C
 * @template {Fixed} F
 * @typedef {{ [K in keyof C]?: Takes<C[K], K extends `${Extract<F[number], number>}` ? true
 *   : false> }} DefinedContent
 */

/**
 * @template {Record<string, Check>} O
 * @template {Fixed} F
 * @typedef {{ [K in keyof O]?: Takes<O[K], K extends F[number] ? true : false> }
 *   & Omit<import('./blueprint.js').Options<typeof COMMON_PROPS, []>, keyof O>} DefinedOptions
 *   its own options, then the common ones it doesn't replace
 */

/**
 * `w.<type>(content..., options)` as `w.define` makes it.
 *
 * @template {readonly Check[]} C
 * @template {Record<string, Check>} O
 * @template {Fixed} F
 * @typedef {(...args: [...DefinedContent<C, F>, DefinedOptions<O, F>?]) => Blueprint}
 *   DefinedWidget
 */

/**
 * @typedef {object} Internal what only Lunebar's own widgets give
 * @property {(content: unknown[], options: Record<string, unknown>) => string | null} [check]
 *   what the content and options together must be, else what's wrong; thrown at the call
 * @property {boolean} [mounted] `render` gets the mount last, for the dropdown it's built in
 */

const COMMON_KEYS = Object.keys(COMMON_PROPS);

/**
 * The primitive a root that takes no common props is put in: a column that hides while what it
 * built is hidden or nothing, so a `w.show` that builds nothing takes no room.
 */
const COLLAPSING = collapsing([]).primitive;

const SPEC = {
    content: list_of(callback, 'a list of checks'),
    options: record_of(callback, 'an object of checks by option'),
    fixed: list_of(
        (v) => (typeof v === 'string' || typeof v === 'number' ? null : 'a name'),
        'a list of option names and content indexes',
    ),
    setup: callback,
    render: callback,
};

/**
 * The `w.<type>(content..., options)` function for a widget made by `render`, typed from its
 * checks.
 *
 * @template {readonly Check[]} [const C=[]]
 * @template {Record<string, Check>} [O=Record<string, Check>]
 * @template {Fixed} [const F=[]]
 * @param {string} type `'facts'`, as in `w.facts`: its class and default `name`
 * @param {OwnSpec<C, O, F>} spec
 * @param {Internal} [internal]
 * @returns {DefinedWidget<C, O, F>}
 */
export function define_widget(type, spec, { check, mounted = false } = {}) {
    const { content = [], options, fixed: kept = [], setup, render } = checked(type, spec);
    const own = Object.keys(options);
    const content_checks = content.map((check, i) => as_prop(check, kept.includes(i)));
    /** @type {import('./blueprint.js').Primitive} */
    const primitive = {
        type,
        content: [],
        structure: true,
        props: { ...COMMON_PROPS, ...props_of(options, kept) },
        build(bp, mount, range) {
            if (!range) return;
            const { given, opts } = lazily_checked(bp, content_checks, own);
            const root = render(given, opts, mount.context, bp.shared, mounted ? mount : undefined);
            if (root !== null) fill(range, [rooted(type, root, bp, own)], mount);
        },
    };
    const checks = prop_checks(primitive.props);
    return (/** @type {unknown[]} */ ...args) => {
        const site = call_site();
        const [given, props] = check_arguments(
            primitive,
            checks,
            content_checks,
            args,
            check,
            site,
        );
        const shared = setup?.(given, pick(props, own));
        return new Blueprint(primitive, props, [], site, { content: given, shared });
    };
}

/**
 * `spec` checked, throwing `w.define: ...` at the caller's line.
 *
 * @param {unknown} type
 * @param {unknown} spec
 * @returns {OwnSpec}
 */
function checked(type, spec) {
    const t = name(type);
    if (t) throw argument_error('w.define', mismatch('the type', t, type));
    const s = /** @type {OwnSpec} checked here */ (check_options('w.define', SPEC, spec));
    if (!s.options || !s.render) throw argument_error('w.define', 'give options and render');
    const bad = (s.fixed ?? []).find((k) =>
        typeof k === 'number' ? !(k in (s.content ?? [])) : !(k in s.options),
    );
    if (bad !== undefined) {
        throw argument_error('w.define', `'fixed': ${describe(bad)} is no option or content`);
    }
    return s;
}

/**
 * The options as props: reactive unless fixed.
 *
 * @param {Record<string, Check>} options
 * @param {Fixed} kept
 * @returns {Record<string, import('./props.js').Prop>}
 */
function props_of(options, kept) {
    return Object.fromEntries(
        Object.entries(options).map(([key, check]) => [key, as_prop(check, kept.includes(key))]),
    );
}

/**
 * @param {Check} check
 * @param {boolean} is_fixed
 */
function as_prop(check, is_fixed) {
    return is_fixed ? fixed(check) : value(check);
}

/**
 * One call's content and options checked at the caller's line.
 *
 * @param {import('./blueprint.js').Primitive} primitive
 * @param {Record<string, import('../checks.js').Check>} checks
 * @param {import('./props.js').Prop[]} content_checks
 * @param {unknown[]} args
 * @param {Internal['check']} together
 * @param {import('./site.js').Site | null} site
 * @returns {[unknown[], Record<string, unknown>]} the content, and the options
 */
function check_arguments(primitive, checks, content_checks, args, together, site) {
    const api = `w.${primitive.type}`;
    const n = content_checks.length;
    if (args.length > n + 1) throw error_at(site, `${api}: too many arguments`);
    const given = Array.from({ length: n }, (_, i) => args[i]);
    given.forEach((v, i) => {
        const expected = passes(content_checks[i], v);
        if (expected) throw error_at(site, `${api}: ${mismatch(`argument ${i + 1}`, expected, v)}`);
    });
    const props = check_call(
        api,
        checks,
        args[n] ?? {},
        site,
        (checked) => together?.(given, checked) ?? null,
    );
    return [given, props];
}

/**
 * The content and the own options for `render`, with each reactive one that can fail its check
 * wrapped to check the values it produces as they're read, reporting a bad one at the call: no
 * effect of its own, and none for a check that passes anything.
 *
 * @param {Blueprint} bp
 * @param {import('./props.js').Prop[]} content_checks
 * @param {string[]} own
 * @returns {{ given: unknown[], opts: Record<string, any> }}
 */
function lazily_checked(bp, content_checks, own) {
    const given = bp.content.map((v, i) =>
        checked_on_read(bp, `argument ${i + 1}`, v, content_checks[i]),
    );
    const opts = Object.fromEntries(
        own
            .filter((key) => key in bp.props)
            .map((key) => [
                key,
                checked_on_read(bp, `'${key}'`, bp.props[key], bp.primitive.props[key]),
            ]),
    );
    return { given, opts };
}

/**
 * `v`, a signal or function, as one that checks what it produces; anything else as it is.
 *
 * @param {Blueprint} bp
 * @param {string} what `argument 1`, `'title'`
 * @param {unknown} v
 * @param {import('./props.js').Prop} prop
 */
function checked_on_read(bp, what, v, prop) {
    if (!prop.reactive || !is_dynamic(v) || prop.check === any) return v;
    // A bad value is reported and passed on, for the widget it reaches to apply or reject as before.
    const verify = (/** @type {unknown} */ got) => {
        const expected = prop.check(got);
        if (expected)
            report_at(
                bp.site,
                `w.${bp.primitive.type}: ${mismatch(what, expected, got)}`,
                'a prop',
            );
        return got;
    };
    // A derive, so a value is checked once per change however many parts read it.
    const view = new Derive(v instanceof Signal ? () => verify(v.get()) : () => verify(v()));
    if (is_writable(v)) forward_writes(view, v);
    return view;
}

/**
 * Gives `view` the writes of `source`, as a part reads whether a reactive option is writable
 * (`w.level`'s `muted`).
 *
 * @param {Signal} view
 * @param {Signal & { set: (value: unknown) => unknown, update?: Function, toggle?: Function }} source
 */
function forward_writes(view, source) {
    const { set, update, toggle } = source;
    const writes = { set, update, toggle };
    for (const [method, write] of Object.entries(writes)) {
        if (typeof write === 'function') {
            Object.defineProperty(view, method, { value: write.bind(source) });
        }
    }
}

/**
 * `root` with the common props given to the widget: they replace its own, but for `class`, which
 * adds; it gets `type` as a class, and `name` defaults to `type`. A root that takes no common
 * props (text, `w.show`, a component) is put in a column that does, hidden while it's empty.
 *
 * @param {string} type
 * @param {Child} root
 * @param {Blueprint} bp
 * @param {string[]} own the widget's own options, which aren't common props even if named so
 */
function rooted(type, root, bp, own) {
    const given = pick(
        bp.props,
        COMMON_KEYS.filter((k) => !own.includes(k)),
    );
    const takes_common = root instanceof Blueprint && 'class' in root.primitive.props;
    const base = takes_common ? root : new Blueprint(COLLAPSING, {}, [root], bp.site);
    const props = { ...base.props };
    if ('tooltip' in given || 'tooltip_markup' in given) {
        delete props.tooltip;
        delete props.tooltip_markup;
    }
    // A root's own `visible` (a component hides while its content does, an empty chip) and the
    // caller's combine: visible only while both hold, never replaced.
    const merged_given =
        props.visible !== undefined && given.visible !== undefined
            ? { ...given, visible: both_visible(props.visible, given.visible) }
            : given;
    Object.assign(props, merged_given, {
        name: given.name ?? type,
        class: [type, ...class_parts(base.props.class), ...class_parts(given.class)],
    });
    return base.with_props(props);
}

/**
 * Two `visible` values read now, as the prop layer reads each: a signal's value, a function's
 * result, else the value itself. True only while both hold.
 *
 * @param {unknown} a
 * @param {unknown} b
 */
function both_visible(a, b) {
    return () => read_visible(a) && read_visible(b);
}

/** @param {unknown} v */
function read_visible(v) {
    if (v instanceof Signal) return v.get() === true;
    if (typeof v === 'function') return v() === true;
    return v === true;
}

/**
 * A `class` prop as the parts of a class list.
 *
 * @param {unknown} v
 * @returns {unknown[]}
 */
function class_parts(v) {
    if (v == null) return [];
    return Array.isArray(v) ? v : [v];
}

/**
 * The entries of `props` named in `keys`.
 *
 * @param {Readonly<Record<string, unknown>>} props
 * @param {string[]} keys
 * @returns {Record<string, any>}
 */
function pick(props, keys) {
    return Object.fromEntries(Object.entries(props).filter(([k]) => keys.includes(k)));
}
