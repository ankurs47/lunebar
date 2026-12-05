// Built-in widgets (builtins.md, "Common rules"): primitives built from primitives, through the
// public API. Each takes its own options and the common props in one object; a common prop given
// replaces the widget's own (an `on_scroll` replaces its scrolling, `tooltip: null` removes its
// tooltip). The widget carries its type class, and its type is its default `name`. A structure
// primitive, so one that's unavailable builds nothing at all.
import { Blueprint, define } from '../widgets/blueprint.js';
import { apply_common } from '../widgets/common.js';
import { COMMON_PROPS } from '../widgets/common_props.js';
import { build } from '../widgets/mount.js';

/**
 * What `render` returns: the content, and the common props the widget sets itself.
 *
 * @typedef {{ child: import('../widgets/blueprint.js').Child,
 *   props?: Record<string, unknown> }} Rendered
 *
 * @typedef {object} Builtin
 * @property {string} type `'clock'`, as in `w.clock`
 * @property {Record<string, import('../widgets/props.js').Prop>} options its own options
 * @property {(options: Record<string, any>) => boolean} [available] `false` builds nothing
 *   (builtins.md, "Hidden, not broken"): a capability it needs is missing
 * @property {(options: Record<string, any>,
 *   context: Partial<import('../widgets/mount.js').Context>) => Rendered} render
 */

/**
 * The `w.<type>(options)` function for a built-in.
 *
 * @param {Builtin} builtin
 */
export function builtin({ type, options, available = () => true, render }) {
    return define({
        type,
        content: [],
        structure: true,
        props: { ...COMMON_PROPS, ...options },
        build(bp, mount, range) {
            const own = pick(bp.props, Object.keys(options));
            if (!range || !available(own)) return;
            const { child, props = {} } = render(own, mount.context);
            const widget = build(child, mount);
            widget.add_class(type);
            const common = { name: type, ...props, ...pick(bp.props, Object.keys(COMMON_PROPS)) };
            apply_common(widget, new Blueprint(bp.primitive, common, [], bp.site), mount);
            range.append(widget);
        },
    });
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
