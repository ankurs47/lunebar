// `w.flow`: children that wrap onto new lines, like chips, as a GtkFlowBox without selection
// (widgets.md).

import { number } from '../checks.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { box_host, fill } from './mount.js';
import { value } from './props.js';
import { Range } from './range.js';
import { Widget } from './widget.js';

/** `w.flow(children, { max_per_line, spacing })`. */
export const flow = define({
    type: 'flow',
    content: ['children'],
    props: { ...COMMON_PROPS, max_per_line: value(number), spacing: value(number) },
    build(bp, mount) {
        const widget = new Widget('flow', { selection_mode: 'none' });
        bind_prop(bp, 'max_per_line', mount, (v) =>
            widget.set('max_children_per_line', Math.max(1, Math.round(v))),
        );
        bind_prop(bp, 'spacing', mount, (v) => {
            const n = Math.max(0, Math.round(v));
            widget.set('row_spacing', n);
            widget.set('column_spacing', n);
        });
        apply_common(widget, bp, mount);
        fill(new Range(box_host(widget)), bp.children, mount);
        return widget;
    },
});
