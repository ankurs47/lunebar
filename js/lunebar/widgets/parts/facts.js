// `w.facts` (widgets.md, "Parts"): the two-column key/value case of `w.table` (table.js): each
// entry is a `[key, value]` pair, the keys in one aligned column. A row hides entirely while its
// value is empty, as `w.fact` did, and the whole grid while every row is; in a longer table,
// leave missing rows out of the list instead.

import { as_signal, Derive } from '../../reactive/signal.js';
import { boolean, number, one_of } from '../../validate/checks.js';
import { each, key_check, list as list_check } from '../primitives/each.js';
import { GAPS } from '../primitives/gap.js';
import { grid } from '../primitives/grid.js';
import { label } from '../primitives/label.js';
import { define_widget } from '../runtime/define.js';
import { is_empty } from '../runtime/props.js';
import { field_text } from './table.js';
import { current } from './text.js';

/**
 * `w.facts(entries, { key, gap, wrap, max_chars })`: a value takes the width left by the keys and
 * ellipsizes past `max_chars`, or wraps with `wrap`.
 */
export const facts = define_widget('facts', {
    content: [list_check],
    options: { key: key_check, gap: one_of(...GAPS), wrap: boolean, max_chars: number },
    fixed: ['key', 'gap', 'wrap', 'max_chars'],
    render([entries], { key, gap, wrap, max_chars }) {
        const shown_rows = new Derive(() => {
            const list = as_signal(entries).get();
            return list.filter((/** @type {unknown[]} */ [, value]) => !is_empty(current(value)))
                .length;
        });
        const cells = (/** @type {unknown[]} */ [caption, value]) => {
            const shown = () => !is_empty(current(value));
            return [
                label(field_text(caption), { class: 'key', xalign: 0, visible: shown }),
                label(field_text(value), {
                    class: 'value',
                    xalign: 1,
                    hexpand: true,
                    visible: shown,
                    wrap,
                    max_chars,
                }),
            ];
        };
        return grid(each(entries, cells, { key }), {
            columns: 2,
            gap,
            visible: () => shown_rows.get() > 0,
        });
    },
});
