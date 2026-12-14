// `w.facts` (widgets.md, "Parts"): the two-column key/value case of `w.table` (table.js): each
// entry is a `[key, value]` pair, the keys in one aligned column. Leave out a missing value by
// leaving its pair out of the list (api.md, "w.each").

import { define_widget } from '../define.js';
import { each, key_check, list as list_check } from '../each.js';
import { grid } from '../grid.js';
import { text_label } from './text.js';

/** `w.facts(entries, { key })`. */
export const facts = define_widget('facts', {
    content: [list_check],
    options: { key: key_check },
    fixed: ['key'],
    render([entries], { key }) {
        const cells = (/** @type {unknown[]} */ [caption, value]) => [
            text_label(caption, 'key', { xalign: 0 }),
            text_label(value, 'value', { xalign: 1 }),
        ];
        return grid(each(entries, cells, { key }), { columns: 2 });
    },
});
