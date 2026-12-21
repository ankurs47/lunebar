// The `gap` prop of `w.row`, `w.column`, `w.group` and `w.grid` (widgets.md, "Gap"): a step of the
// theme's space scale, as the class `gap-<step>` whose `border-spacing` base.css sets. Never GTK's
// `spacing` property, which GTK adds to `border-spacing` and which ignores `--density`.

import { one_of } from '../../validate/checks.js';
import { bind_prop } from '../runtime/bind.js';
import { value } from '../runtime/props.js';

/** The steps, smallest first: `none` is no space, the rest read `--_space-1` to `--_space-4`. */
export const GAPS = /** @type {const} */ (['none', 'xs', 'sm', 'md', 'lg']);

const step = one_of(...GAPS);

/**
 * A step, or `null` (or `undefined`, as a pending signal gives) for the role's default, as the
 * common closed sets take it.
 *
 * @type {import('../../validate/checks.js').Check<(typeof GAPS)[number] | null>}
 */
const gap_check = (v) => (v == null ? null : step(v));

/** The `gap` prop's descriptor. */
export const gap_prop = value(gap_check);

/**
 * Binds `gap` to the class `gap-<step>` on `widget`, replaced as the value changes; without
 * `gap`, or while it is `null`, the widget keeps its role's default spacing.
 *
 * @param {import('../runtime/widget.js').Widget} widget
 * @param {import('../runtime/blueprint.js').Blueprint} bp
 * @param {import('../runtime/mount.js').Mount} mount
 */
export function bind_gap(widget, bp, mount) {
    /** @type {string | null} */
    let added = null;
    bind_prop(bp, 'gap', mount, (/** @type {string | null | undefined} */ v) => {
        if (added) widget.remove_class(added);
        added = v == null ? null : `gap-${v}`;
        if (added) widget.add_class(added);
    });
}
