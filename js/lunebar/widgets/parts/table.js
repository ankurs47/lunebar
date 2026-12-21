// `w.table` (widgets.md, "Parts"): rows of cells in aligned columns, as a grid; text cells in
// the first column may be keys. `w.facts` (facts.js) is its two-column key/value case.

import { IconRef } from '../../icons/icon.js';
import { value_of } from '../../reactive/signal.js';
import { boolean, number, one_of } from '../../validate/checks.js';
import { each, key_check, list as list_check } from '../primitives/each.js';
import { GAPS } from '../primitives/gap.js';
import { grid } from '../primitives/grid.js';
import { label } from '../primitives/label.js';
import { Blueprint } from '../runtime/blueprint.js';
import { define_widget } from '../runtime/define.js';

/** `w.table(rows, { columns, keys, key, gap })`; 2 columns by default. */
export const table = define_widget('table', {
    content: [list_check],
    options: { columns: number, keys: boolean, key: key_check, gap: one_of(...GAPS) },
    fixed: ['keys', 'key', 'gap'],
    render([rows], { columns = 2, keys = false, key, gap }) {
        const cells = (
            /** @type {unknown[]} the cell fields, as `w.each` gives them */ fields,
            /** @type {import('../../reactive/signal.js').Signal} the row's item */ item,
        ) => {
            const raw = Array.isArray(item.get()) ? /** @type {unknown[]} */ (item.get()) : [];
            return fields.map((f, i) => cell(f, raw[i], keys && i === 0));
        };
        return grid(each(rows, cells, { key }), { columns, gap });
    },
});

/**
 * A cell: a widget or an icon reference as the item has it, else its field's text as a label;
 * a key column's text cells are `.key`. A field that holds a function is called, as a prop's
 * function would be.
 *
 * @param {unknown} field the cell as a signal (`w.each` fields)
 * @param {unknown} raw the cell as the item has it
 * @param {boolean} is_key
 */
function cell(field, raw, is_key) {
    if (raw instanceof Blueprint || raw instanceof IconRef) return raw;
    return label(field_text(field), { class: is_key ? 'key' : null, xalign: 0 });
}

/**
 * A cell's text: its field's value, or what the function it holds returns (tracked, so a change
 * in what the function reads re-renders it).
 *
 * @param {unknown} field
 */
export function field_text(field) {
    return () => {
        const v = value_of(field);
        return typeof v === 'function' ? v() : v;
    };
}
