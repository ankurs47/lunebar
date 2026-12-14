// `w.table` (widgets.md, "Parts"): rows of cells in aligned columns, as a grid; text cells in
// the first column may be keys. `w.facts` (facts.js) is its two-column key/value case.
import { boolean, number } from '../../checks.js';
import { IconRef } from '../../icons/icon.js';
import { Blueprint } from '../blueprint.js';
import { define_widget } from '../define.js';
import { each, key_check, list as list_check } from '../each.js';
import { grid } from '../grid.js';
import { label } from '../label.js';

/** `w.table(rows, { columns, keys, key })`; 2 columns by default. */
export const table = define_widget('table', {
    content: [list_check],
    options: { columns: number, keys: boolean, key: key_check },
    fixed: ['key'],
    render([rows], { columns = 2, keys = false, key }) {
        const cells = (/** @type {unknown} */ row) => {
            const list = Array.isArray(row) ? row : [];
            return list.map((c, i) => cell(c, keys && i === 0));
        };
        return grid(each(rows, cells, { key }), { columns });
    },
});

/**
 * A cell: a widget or an icon reference as it is, else its text as a label; a key column's text
 * cells are `.key`.
 *
 * @param {unknown} c
 * @param {boolean} is_key
 */
function cell(c, is_key) {
    if (c instanceof Blueprint || c instanceof IconRef) return c;
    return label(/** @type {import('./text.js').Text} a text cell */ (c), {
        class: is_key ? 'key' : null,
        xalign: 0,
    });
}
