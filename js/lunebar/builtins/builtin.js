// Built-in widgets (builtins.md, "Common rules") and behaviour widgets (widgets.md): primitives
// built from primitives, through the public API. Each takes its content, its own options and the
// common props; a common prop given replaces the widget's own (an `on_scroll` replaces its
// scrolling, `tooltip: null` removes its tooltip). The widget carries its type class, and its
// type is its default `name`. A structure primitive, so one that's unavailable builds nothing at
// all. One rendered as another (`w.power_profile` as a `w.cycle`) is one widget with both
// classes, its props given to the other's as a user's would be, but for `class`, which adds.
import { caps } from '../caps.js';
import { Signal } from '../signal.js';
import { svc } from '../svc.js';
import { Blueprint, define } from '../widgets/blueprint.js';
import { apply_common } from '../widgets/common.js';
import { COMMON_PROPS } from '../widgets/common_props.js';
import { build } from '../widgets/mount.js';
import { fixed } from '../widgets/props.js';

const COMMON_KEYS = Object.keys(COMMON_PROPS);

/** @typedef {keyof import('../svc.js').Services} ServiceName */

/**
 * A `source` check: an object with a signal named `field`.
 *
 * @param {string} field
 * @returns {import('../checks.js').Check}
 */
export const service_with = (field) => (v) =>
    /** @type {any} */ (v)?.[field] instanceof Signal ? null : `a service with ${field}`;

/**
 * The service a part shows: `source`, else the built-in one.
 *
 * @template {ServiceName} N
 * @param {import('../svc.js').Services[N] | undefined} source
 * @param {N} name
 * @returns {import('../svc.js').Services[N]}
 */
export function service_of(source, name) {
    return source ?? svc[name];
}

/**
 * What `render` returns: the content, and the common props the widget sets itself.
 *
 * @typedef {{ child: import('../widgets/blueprint.js').Child,
 *   props?: Record<string, unknown> }} Rendered
 *
 * @typedef {object} Builtin
 * @property {string} type `'clock'`, as in `w.clock`
 * @property {string[]} [content] the arguments before the options (`w.meter(icon, value)`), each
 *   also described in `options`
 * @property {Record<string, import('../widgets/props.js').Prop>} options its own options
 * @property {{ name: ServiceName, field: string, caps?: (keyof import('../caps.js').Caps)[] }}
 *   [service] the service it shows: `svc[name]`, or the `source` option, a service with a signal
 *   `field`, in its place. `render` gets it as `source`, and `caps` to go by: `bar.caps`, or all
 *   of them for a given source. Without one, it builds only with every capability in `caps`.
 * @property {(options: Record<string, any>) => boolean} [available] `false` builds nothing
 *   (builtins.md, "Hidden, not broken"): a capability it needs is missing
 * @property {(props: Record<string, unknown>) => string | null} [check] as a primitive's
 * @property {(options: Record<string, any>,
 *   context: Partial<import('../widgets/mount.js').Context>,
 *   mount: import('../widgets/mount.js').Mount) => Rendered} render
 */

/** @type {WeakMap<object, (bp: Blueprint, mount: import('../widgets/mount.js').Mount) => any>} */
const widget_makers = new WeakMap();

/**
 * The `w.<type>(content..., options)` function for a built-in.
 *
 * @param {Builtin} given
 */
export function builtin(given) {
    const { type, content = [], service } = given;
    const options = service
        ? { ...given.options, source: fixed(service_with(service.field)) }
        : given.options;
    const builtin = { ...given, options };
    const primitive = {
        type,
        content,
        structure: true,
        props: { ...COMMON_PROPS, ...options },
        check: given.check,
        /**
         * @param {Blueprint} bp
         * @param {import('../widgets/mount.js').Mount} mount
         * @param {import('../widgets/range.js').Range} [range]
         */
        build(bp, mount, range) {
            const widget = range ? make(builtin, bp, mount) : null;
            if (widget) range?.append(widget);
        },
    };
    widget_makers.set(primitive, (bp, mount) => make(builtin, bp, mount));
    return define(primitive);
}

/**
 * `own` with its service resolved, and the capabilities it may go by; null when one is missing.
 *
 * @param {Builtin['service']} service
 * @param {Record<string, any>} own
 * @returns {Record<string, any> | null}
 */
function with_service(service, own) {
    if (!service) return own;
    const given = own.source !== undefined;
    const usable = given ? all_caps() : caps;
    if (!(service.caps ?? []).every((c) => usable[c])) return null;
    return { ...own, source: service_of(own.source, service.name), caps: usable };
}

/** Every capability, as a given source is taken to have them. */
function all_caps() {
    return /** @type {Readonly<import('../caps.js').Caps>} same keys, all true */ (
        Object.fromEntries(Object.keys(caps).map((c) => [c, true]))
    );
}

/**
 * The built-in's one widget, or null while it's unavailable.
 *
 * @param {Builtin} builtin
 * @param {Blueprint} bp
 * @param {import('../widgets/mount.js').Mount} mount
 * @returns {import('../widgets/widget.js').Widget | null}
 */
function make({ type, options, service, available = () => true, render }, bp, mount) {
    const own = with_service(service, pick(bp.props, Object.keys(options)));
    if (!own || !available(own)) return null;
    const { child, props = {} } = render(own, mount.context, mount);
    /** @type {Record<string, unknown>} */
    const common = { name: type, ...props, ...pick(bp.props, COMMON_KEYS) };
    const maker = child instanceof Blueprint ? widget_makers.get(child.primitive) : undefined;
    let widget;
    if (maker && child instanceof Blueprint) {
        const { class: added, ...rest } = common;
        const given = { ...child.props, ...rest };
        widget = maker(new Blueprint(child.primitive, given, child.children, child.site), mount);
        // The user's classes join the built-in's state classes (`.charging`), not replace them.
        if (widget && 'class' in common) {
            apply_common(widget, new Blueprint(bp.primitive, { class: added }, [], bp.site), mount);
        }
    } else {
        widget = build(child, mount);
        apply_common(widget, new Blueprint(bp.primitive, common, [], bp.site), mount);
    }
    widget?.add_class(type);
    return widget;
}

/**
 * The entries of `props` named in `keys`.
 *
 * @param {Readonly<Record<string, unknown>>} props
 * @param {string[]} keys
 */
function pick(props, keys) {
    return Object.fromEntries(Object.entries(props).filter(([k]) => keys.includes(k)));
}
