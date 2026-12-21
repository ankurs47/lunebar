// `w.flow`: children that wrap onto new lines, like chips, as a GtkFlowBox without selection
// (widgets.md).

import { boolean, number } from '../../validate/checks.js';
import { bind_prop } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { fill_box } from '../runtime/mount.js';
import { value } from '../runtime/props.js';

/** `w.flow(children, { max_per_line, spacing, homogeneous })`; `homogeneous`: equal widths. */
export const flow = define({
    type: 'flow',
    content: ['children'],
    props: {
        ...COMMON_PROPS,
        max_per_line: value(number),
        spacing: value(number),
        homogeneous: value(boolean),
    },
    build(bp, mount) {
        const widget = mount.widget('flow', { selection_mode: 'none' });
        bind_prop(bp, 'homogeneous', mount, (v) => widget.set('homogeneous', v));
        bind_prop(bp, 'max_per_line', mount, (v) =>
            widget.set('max_children_per_line', Math.max(1, Math.round(v))),
        );
        bind_prop(bp, 'spacing', mount, (v) => {
            const n = Math.max(0, Math.round(v));
            widget.set('row_spacing', n);
            widget.set('column_spacing', n);
        });
        const placed = apply_common(widget, bp, mount);
        fill_box(widget, bp.children, mount);
        return placed;
    },
});
