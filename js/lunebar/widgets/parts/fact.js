// `w.fact` (widgets.md, "Parts"): a caption and its value on one row, hidden while the value is.
import { text } from '../../checks.js';
import { row } from '../box.js';
import { define_widget } from '../define.js';
import { label } from '../label.js';
import { text_label, text_of } from './text.js';

/** `w.fact(caption, value)`. */
export const fact = define_widget('fact', {
    content: [text, text],
    options: {},
    render([caption, value]) {
        const shown = text_of(value);
        return row(
            [
                text_label(caption, 'caption', { hexpand: true }),
                label(shown.text, { class: 'value', xalign: 1 }),
            ],
            { visible: shown.shown },
        );
    },
});
