// `w.row` and `w.column`: children in a line, as a GtkBox (widgets.md).
import Gtk from 'gi://Gtk?version=4.0';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common, COMMON_PROPS } from './common.js';
import { box_host, fill } from './mount.js';
import { boolean, number, value } from './props.js';
import { Range } from './range.js';

/**
 * @param {'row' | 'column'} type
 * @param {Gtk.Orientation} orientation
 */
function box(type, orientation) {
    return define({
        type,
        main: null,
        children: 'many',
        props: { ...COMMON_PROPS, spacing: value(number), homogeneous: value(boolean) },
        build(bp, mount) {
            const widget = new Gtk.Box({ orientation });
            bind_prop(bp, 'spacing', mount, (v) => widget.set_spacing(v));
            bind_prop(bp, 'homogeneous', mount, (v) => widget.set_homogeneous(v));
            apply_common(widget, bp, mount);
            fill(new Range(box_host(widget)), bp.children, mount);
            return widget;
        },
    });
}

/** `w.row({ spacing }, children)`: children side by side. */
export const row = box('row', Gtk.Orientation.HORIZONTAL);

/** `w.column({ spacing }, children)`: children one above the other. */
export const column = box('column', Gtk.Orientation.VERTICAL);
