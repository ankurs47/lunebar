// `w.ranked` (widgets.md, "Parts"): one row of a ranking: the name, the figure (as a share of
// `max`, the first row's by default) and a bar of that share. A top-by list's rows.
import { number, optional_number, text } from '../../checks.js';
import { as_signal, Derive } from '../../signal.js';
import { row } from '../box.js';
import { define_widget } from '../define.js';
import { label } from '../label.js';
import { format_check, formatted } from '../meter.js';
import { progress } from '../progress.js';
import { text_label } from './text.js';

/** `w.ranked(name, figure, { max, format })`; `max` 100 and `format` 'percent' by default. */
export const ranked = define_widget('ranked', {
    content: [text, optional_number],
    options: { max: number, format: format_check },
    render([name, figure], { max = 100, format = 'percent' }) {
        const v = as_signal(figure);
        const percent = new Derive(() => {
            const n = v.get();
            return typeof n === 'number' ? (100 * n) / max : null;
        });
        const level = new Derive(() => (typeof v.get() === 'number' ? v.get() : 0));
        const shown = format === false ? null : formatted(v, percent, format);
        return row([
            text_label(name, 'name', { xalign: 0, hexpand: true }),
            shown && label(shown, { class: 'figure', xalign: 1 }),
            progress(level, { max }),
        ]);
    },
});
