// `w.row` and `w.column`: children in a line, as a GtkBox (widgets.md).

import { boolean } from '../checks.js';
import { bind_props } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { bind_gap, gap_prop } from './gap.js';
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
        props: { ...COMMON_PROPS, gap: gap_prop, homogeneous: value(boolean) },
        build(bp, mount) {
            const widget = mount.widget('box', { orientation });
            widget.add_class(type);
            bind_gap(widget, bp, mount);
            bind_props(widget, bp, mount, { homogeneous: 'homogeneous' });
            const placed = apply_common(widget, bp, mount);
            fill_box(widget, bp.children, mount);
            return placed;
        },
    });
}

/** `w.row(children, { gap })`: children side by side. */
export const row = box('row', 'horizontal');

/** `w.column(children, { gap })`: children one above the other. */
export const column = box('column', 'vertical');
