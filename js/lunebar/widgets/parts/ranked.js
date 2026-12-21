// `w.ranked` (widgets.md, "Parts"): one row of a ranking: the name, the figure (as a share of
// `max`) and a bar of that share. `max` is 100 by default (figures as percentages); a ranking
// passes its first row's figure.

import { as_signal, Derive } from '../../reactive/signal.js';
import { number, optional_number, text } from '../../validate/checks.js';
import { format_check, formatted } from '../controls/meter.js';
import { row } from '../primitives/box.js';
import { label } from '../primitives/label.js';
import { progress } from '../primitives/progress.js';
import { define_widget } from '../runtime/define.js';
import { current, text_label } from './text.js';

/** `w.ranked(name, figure, { max, format })`; `format` 'percent' by default. */
export const ranked = define_widget('ranked', {
    content: [text, optional_number],
    options: { max: number, format: format_check },
    // A function `format` formats the figure; reactive, it would be read as a getter.
    fixed: ['format'],
    render([name, figure], { max = 100, format = 'percent' }) {
        const v = as_signal(figure);
        const percent = new Derive(() => {
            const n = v.get();
            return typeof n === 'number' && current(max) > 0 ? (100 * n) / current(max) : null;
        });
        const level = new Derive(() => {
            const n = v.get();
            return typeof n === 'number' && current(max) > 0 ? n : 0;
        });
        const span = () => Math.max(current(max), 1);
        const shown = format === false ? null : formatted(v, percent, format);
        return row([
            text_label(name, 'name', { xalign: 0, hexpand: true }),
            shown && label(shown, { class: 'figure', xalign: 1 }),
            progress(level, { max: span }),
        ]);
    },
});
