// `w.grid`: children in rows and columns, as a GtkGrid (widgets.md). Children fill cells left to
// right and wrap after `columns`; a child's `span` takes that many cells. `w.each` and `w.show`
// inside insert children in order, and the cells are laid out again.

import { number } from '../checks.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { mark_own_spacing } from './box.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { fill } from './mount.js';
import { value } from './props.js';
import { Range } from './range.js';
import { span_of, unwatch_span, watch_span } from './span.js';
import { Widget } from './widget.js';

/** `w.grid(children, { columns, spacing })`; 2 columns by default. */
export const grid = define({
    type: 'grid',
    content: ['children'],
    props: { ...COMMON_PROPS, columns: value(number), spacing: value(number) },
    build(bp, mount) {
        const widget = new Widget('grid');
        const cells = new Cells(widget);
        bind_prop(bp, 'columns', mount, (v) => cells.set_columns(v));
        // GTK adds the CSS `border-spacing` to these, as a box's: `own_spacing` keeps the prop
        // alone (box.js).
        bind_prop(bp, 'spacing', mount, (v) => {
            widget.set('column_spacing', v);
            widget.set('row_spacing', v);
        });
        mark_own_spacing(widget, bp);
        const placed = apply_common(widget, bp, mount);
        fill(new Range(cells), bp.children, mount);
        return placed;
    },
});

/** A grid's children in order, as a range's host, laid out into cells on each change. */
class Cells {
    /** @type {Widget[]} */
    children = [];
    columns = 2;

    /** @param {Widget} grid */
    constructor(grid) {
        this.grid = grid;
    }

    /** @param {number} n */
    set_columns(n) {
        this.columns = Math.max(1, Math.round(n));
        this.layout();
    }

    /**
     * @param {Widget} widget
     * @param {Widget | null} after
     */
    place(widget, after) {
        const at = this.children.indexOf(widget);
        if (at >= 0) this.children.splice(at, 1);
        this.children.splice(after ? this.children.indexOf(after) + 1 : 0, 0, widget);
        watch_span(widget, () => this.layout());
        this.layout();
    }

    /** @param {Widget} widget */
    remove(widget) {
        this.children = this.children.filter((c) => c !== widget);
        unwatch_span(widget);
        this.grid.remove(widget);
        this.layout();
    }

    layout() {
        const cells = cell_positions(this.children.map(span_of), this.columns);
        cells.forEach(([column, row, width], i) => {
            this.grid.invoke('attach', this.children[i], column, row, width);
        });
    }
}

/**
 * Where each child goes, left to right: `[column, row, width]`. A child wider than what's left of
 * a row starts the next one; one wider than the grid is cut to its width.
 *
 * @param {number[]} spans
 * @param {number} columns
 * @returns {[number, number, number][]}
 */
export function cell_positions(spans, columns) {
    let [column, row] = [0, 0];
    return spans.map((span) => {
        const width = Math.min(span, columns);
        if (column + width > columns) [column, row] = [0, row + 1];
        const cell = /** @type {[number, number, number]} */ ([column, row, width]);
        column += width;
        return cell;
    });
}
