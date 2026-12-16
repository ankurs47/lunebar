// The `gap` prop of `w.row`, `w.column`, `w.group` and `w.grid` (widgets.md, "Gap"): a step of the
// theme's space scale, as the class `gap-<step>` whose `border-spacing` base.css sets. Never GTK's
// `spacing` property, which GTK adds to `border-spacing` and which ignores `--density`.

import { one_of } from '../checks.js';
import { bind_prop } from './bind.js';
import { value } from './props.js';

/** The steps, smallest first: `none` is no space, the rest read `--_space-1` to `--_space-4`. */
export const GAPS = /** @type {const} */ (['none', 'xs', 'sm', 'md', 'lg']);

const step = one_of(...GAPS);

/** The `gap` prop's descriptor: a step, or `null` for the role's default. */
export const gap_prop = value(
    /** @type {import('../checks.js').Check<string | null>} */ (v) => (v === null ? null : step(v)),
);

/**
 * Binds `gap` to the class `gap-<step>` on `widget`, replaced as the value changes; without
 * `gap`, or while it is `null`, the widget keeps its role's default spacing.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
export function bind_gap(widget, bp, mount) {
    /** @type {string | null} */
    let added = null;
    bind_prop(bp, 'gap', mount, (/** @type {string | null} */ v) => {
        if (added) widget.remove_class(added);
        added = v === null ? null : `gap-${v}`;
        if (added) widget.add_class(added);
    });
}
