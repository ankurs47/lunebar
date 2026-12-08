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
            bind_props(widget, bp, mount, { spacing: 'spacing', homogeneous: 'homogeneous' });
            apply_common(widget, bp, mount);
            fill_box(widget, bp.children, mount);
            return widget;
        },
    });
}

/** `w.row(children, { spacing })`: children side by side. */
export const row = box('row', 'horizontal');

/** `w.column(children, { spacing })`: children one above the other. */
export const column = box('column', 'vertical');
