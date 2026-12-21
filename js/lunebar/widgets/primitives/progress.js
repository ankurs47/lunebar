// `w.progress`: a bar filled to a level, as a GtkLevelBar (widgets.md). `marks` name the bands
// above thresholds, `{ warning: 70, critical: 90 }`, which become the filled block's class in CSS
// (`levelbar block.filled.warning`); below the lowest mark the block is `.normal`.

import { name, number, orientation, record_of } from '../../validate/checks.js';
import { bind_prop } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { Bounds } from '../runtime/bounds.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { value } from '../runtime/props.js';
import { Widget } from '../runtime/widget.js';

/** GtkLevelBar's own offsets, which mean nothing on a scale other than 0 to 1. */
const GTK_OFFSETS = ['low', 'high', 'full'];

/** @type {import('../runtime/props.js').Check} */
export const marks_check = record_of(number, 'an object of thresholds by class name', name);

/** `w.progress(value, { min, max, marks, orientation })`; `min` is 0 and `max` 100 by default. */
export const progress = define({
    type: 'progress',
    content: ['value'],
    props: {
        ...COMMON_PROPS,
        value: value(number),
        min: value(number),
        max: value(number),
        marks: value(marks_check),
        orientation: value(orientation),
    },
    build(bp, mount) {
        const widget = mount.widget('level_bar');
        const bounds = new Bounds(widget, 'min_value', 'max_value', 100);
        let level = 0;
        /** @type {Record<string, number>} */
        let marks = {};
        let offsets = GTK_OFFSETS;
        const show = () => widget.set('value', bounds.clamp(level));
        // GTK keeps offsets within the range, so they're placed again when it changes.
        const place_marks = () => {
            offsets = replace_offsets(widget, offsets, offset_bands(marks, bounds.min, bounds.max));
        };
        place_marks();
        // GTK clamps the value to the range when it's set, so it's set again after the range.
        bounds.bind(bp, mount, () => {
            place_marks();
            show();
        });
        bind_prop(bp, 'value', mount, (v) => {
            level = v;
            show();
        });
        bind_prop(bp, 'marks', mount, (v) => {
            marks = v;
            place_marks();
        });
        bind_orientation(widget, bp, mount);
        return apply_common(widget, bp, mount);
    },
});

/**
 * The orientation, horizontal by default; a horizontal bar is centered vertically unless given
 * `valign`, so it keeps its height in a row taller than it rather than stretching.
 *
 * @param {Widget} widget
 * @param {import('../runtime/blueprint.js').Blueprint} bp
 * @param {import('../runtime/mount.js').Mount} mount
 */
function bind_orientation(widget, bp, mount) {
    const own_valign = 'valign' in bp.props;
    /** @param {string} o */
    const apply = (o) => {
        widget.set('orientation', o);
        // A level rises: GTK fills a vertical bar from the top unless inverted.
        widget.set('inverted', o === 'vertical');
        if (!own_valign) widget.set('valign', o === 'horizontal' ? 'center' : 'fill');
    };
    if ('orientation' in bp.props) bind_prop(bp, 'orientation', mount, apply);
    else apply('horizontal');
}

/**
 * Replaces the bar's offsets with `bands`.
 *
 * @param {Widget} bar
 * @param {string[]} old the offsets' names now
 * @param {[string, number][]} bands
 * @returns {string[]} the new offsets' names
 */
function replace_offsets(bar, old, bands) {
    for (const n of old) bar.invoke('remove_offset_value', n);
    for (const [n, at] of bands) bar.invoke('add_offset_value', n, at);
    return bands.map(([n]) => n);
}

/**
 * Marks as GTK offsets, which must lie within the range. GTK gives the block the class of the
 * first offset at or above the value, so each band is named at the threshold above it:
 * `{ warning: 70, critical: 90 }` on 0 to 100 is
 * `[['normal', 70], ['warning', 90], ['critical', 100]]`.
 *
 * @param {Record<string, number>} marks
 * @param {number} min
 * @param {number} max
 * @returns {[string, number][]}
 */
export function offset_bands(marks, min, max) {
    const top = Math.max(min, max);
    const sorted = Object.entries(marks).sort(([, a], [, b]) => a - b);
    if (sorted.length === 0) return [];
    const names = ['normal', ...sorted.map(([n]) => n)];
    const tops = [...sorted.map(([, at]) => Math.min(Math.max(at, min), top)), top];
    return names.map((n, i) => [n, tops[i]]);
}
