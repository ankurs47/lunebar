// `w.row` and `w.column`: children in a line, as a GtkBox (widgets.md).

import { boolean, number } from '../checks.js';
import { bind_props } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { fill_box } from './mount.js';
import { value } from './props.js';
import { Widget } from './widget.js';

/**
 * @param {'row' | 'column'} type
 * @param {'horizontal' | 'vertical'} orientation
 */
function box(type, orientation) {
    return define({
        type,
        content: ['children'],
        props: { ...COMMON_PROPS, spacing: value(number), homogeneous: value(boolean) },
        build(bp, mount) {
            const widget = new Widget('box', { orientation });
            widget.add_class(type);
            mark_own_spacing(widget, bp);
            bind_props(widget, bp, mount, { spacing: 'spacing', homogeneous: 'homogeneous' });
            const placed = apply_common(widget, bp, mount);
            fill_box(widget, bp.children, mount);
            return placed;
        },
    });
}

/**
 * The theme's spacing comes from `border-spacing` on the box's type class (`row`, `column`,
 * `group`), and GTK adds the `spacing` property to it; so a box given `spacing` is marked
 * `own_spacing`, which `base.css` sets to none.
 *
 * @param {Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 */
export function mark_own_spacing(widget, bp) {
    if (bp.props.spacing !== undefined) widget.add_class('own_spacing');
}

/** `w.row(children, { spacing })`: children side by side. */
export const row = box('row', 'horizontal');

/** `w.column(children, { spacing })`: children one above the other. */
export const column = box('column', 'vertical');
