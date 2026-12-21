// `w.grid`: children in rows and columns, as a GtkGrid (widgets.md). Children fill cells left to
// right and wrap after `columns`; a child's `span` takes that many cells. `w.each` and `w.show`
// inside insert children in order, and the cells are laid out again: once per batch of changes (a
// microtask), attaching only the children whose cell changed.

import { boolean, number } from '../../validate/checks.js';
import { bind_prop } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { fill } from '../runtime/mount.js';
import { value } from '../runtime/props.js';
import { Range } from '../runtime/range.js';
import { Widget } from '../runtime/widget.js';
import { bind_gap, gap_prop } from './gap.js';
import { span_of, unwatch_span, watch_span } from './span.js';

/** `w.grid(children, { columns, gap, homogeneous })`; 2 columns by default; `homogeneous`: equal columns. */
export const grid = define({
    type: 'grid',
    content: ['children'],
    props: { ...COMMON_PROPS, columns: value(number), gap: gap_prop, homogeneous: value(boolean) },
    build(bp, mount) {
        const widget = mount.widget('grid');
        const cells = new Cells(widget);
        mount.owner.on_cleanup(() => cells.close());
        bind_prop(bp, 'columns', mount, (v) => cells.set_columns(v));
        bind_prop(bp, 'homogeneous', mount, (v) => widget.set('column_homogeneous', v));
        bind_gap(widget, bp, mount);
        const placed = apply_common(widget, bp, mount);
        fill(new Range(cells), bp.children, mount);
        cells.flush();
        return placed;
    },
});

/** A grid's children in order, as a range's host, laid out into cells on each change. */
class Cells {
    /** @type {Widget[]} */
    children = [];
    columns = 2;
    /** @type {WeakMap<Widget, string>} the cell each child was last attached at */
    #attached = new WeakMap();
    #pending = false;
    #closed = false;

    /** @param {Widget} grid */
    constructor(grid) {
        this.grid = grid;
    }

    /** @param {number} n */
    set_columns(n) {
        const columns = Math.max(1, Math.round(n));
        if (columns === this.columns) return;
        this.columns = columns;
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
        this.#attached.delete(widget);
        this.grid.remove(widget);
        this.layout();
    }

    /** Lays out once however many changes come before the microtask runs. */
    layout() {
        if (this.#pending || this.#closed) return;
        this.#pending = true;
        queueMicrotask(() => {
            if (this.#pending) this.flush();
        });
    }

    /** Lays out now what changed since the last layout; only moved or resized cells are attached. */
    flush() {
        this.#pending = false;
        if (this.#closed) return;
        const cells = cell_positions(this.children.map(span_of), this.columns);
        cells.forEach((cell, i) => {
            const child = this.children[i];
            const key = cell.join(',');
            if (this.#attached.get(child) === key) return;
            this.#attached.set(child, key);
            this.grid.invoke('attach', child, ...cell);
        });
    }

    /** Stops laying out: the grid is freed. */
    close() {
        this.#closed = true;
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
