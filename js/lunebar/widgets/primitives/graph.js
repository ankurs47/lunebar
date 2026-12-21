// `w.graph`: a sparkline, area or bar chart of a list of numbers, drawn by Lunebar's own widget
// (widgets.md). It draws the list it's given; `bar.history(signal, n)` keeps one. The line is CSS
// `color`, the area is that colour faded, and `.reference` colours the dashed reference line.

import { boolean, numbers, one_of, optional_number } from '../../validate/checks.js';
import { bind_prop, bind_props } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { value } from '../runtime/props.js';

/** `w.graph(values, { kind, min, max, reference, smooth })`; `kind` is `line`, `area` or `bars`. */
export const graph = define({
    type: 'graph',
    content: ['values'],
    props: {
        ...COMMON_PROPS,
        values: value(numbers),
        kind: value(one_of('line', 'area', 'bars')),
        min: value(optional_number),
        max: value(optional_number),
        reference: value(optional_number),
        smooth: value(boolean),
    },
    build(bp, mount) {
        const widget = mount.widget('graph');
        bind_prop(bp, 'values', mount, (v) =>
            widget.set(
                'values',
                v.filter((/** @type {unknown} */ n) => typeof n === 'number'),
            ),
        );
        bind_props(widget, bp, mount, { kind: 'kind', smooth: 'smooth' });
        // A value that isn't finite is the widget's "none": the data's own range, no reference
        // line. Infinity, as GLib refuses NaN for a property.
        for (const prop of ['min', 'max', 'reference']) {
            bind_prop(bp, prop, mount, (v) => widget.set(prop, v ?? Number.POSITIVE_INFINITY));
        }
        return apply_common(widget, bp, mount);
    },
});
