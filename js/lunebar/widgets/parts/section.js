// `w.section` (widgets.md, "Parts"): a caption over rows, hidden while every row is.
import { text } from '../../checks.js';
import { define_widget } from '../define.js';
import { collapsing } from './collapsing.js';
import { child, text_label } from './text.js';

/** `w.section(title, children)`. */
export const section = define_widget('section', {
    content: [text, child],
    options: {},
    fixed: [1],
    render([title, children]) {
        return collapsing(children ?? [], { caption: text_label(title, 'caption') });
    },
});
