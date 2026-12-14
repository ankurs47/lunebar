// `w.facts` (widgets.md, "Parts"): the two-column key/value case of `w.table` (table.js): each
// entry is a `[key, value]` pair, the keys in one aligned column. A row hides entirely while its
// value is empty, as `w.fact` did; in a longer table, leave missing rows out of the list instead.

import { define_widget } from '../define.js';
import { each, key_check, list as list_check } from '../each.js';
import { grid } from '../grid.js';
import { label } from '../label.js';
import { field_text } from './table.js';

/** `w.facts(entries, { key })`. */
export const facts = define_widget('facts', {
    content: [list_check],
    options: { key: key_check },
    fixed: ['key'],
    render([entries], { key }) {
        const cells = (/** @type {unknown[]} */ [caption, value]) => {
            const shown = () => {
                const v = field_text(value)();
                return v != null && v !== false && v !== '';
            };
            return [
                label(field_text(caption), { class: 'key', xalign: 0, visible: shown }),
                label(field_text(value), { class: 'value', xalign: 1 }),
            ];
        };
        return grid(each(entries, cells, { key }), { columns: 2 });
    },
});
