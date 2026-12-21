// `w.section` (widgets.md, "Parts"): a caption over rows, hidden while every row is; a card of its
// own (`.card`), or with `flat` just the caption and rows, for a section inside another surface.
import { boolean, text } from '../../validate/checks.js';
import { define_widget } from '../runtime/define.js';
import { collapsing } from './collapsing.js';
import { child, text_label } from './text.js';

/** `w.section(title, children, { flat })`. */
export const section = define_widget('section', {
    content: [text, child],
    options: { flat: boolean },
    fixed: [1, 'flat'],
    render([title, children], { flat = false }) {
        return collapsing(children ?? [], {
            caption: text_label(title, 'caption'),
            class: flat ? 'flat' : 'card',
        });
    },
});
