// `w.chip` (widgets.md, "Parts"): a pill of text and an optional icon, tinted by its tone and
// variant, clickable with `on_click`: a header's pill, a tag, a count. Hidden while its text is.
import { handler, text } from '../../validate/checks.js';
import { row } from '../primitives/box.js';
import { button } from '../primitives/button.js';
import { icon_check, icon as icon_widget } from '../primitives/icon.js';
import { define_widget } from '../runtime/define.js';
import { text_label, text_of } from './text.js';

/** `w.chip(text, { icon, on_click })`. */
export const chip = define_widget('chip', {
    content: [text],
    options: { icon: icon_check, on_click: handler },
    fixed: ['on_click'],
    render([text], { icon, on_click }) {
        const { text: label_text, shown } = text_of(text);
        const visible = () => (typeof shown === 'function' ? shown() : shown);
        const content = row(
            [icon !== undefined && icon_widget(icon), text_label(label_text, null)],
            { visible: on_click === undefined ? visible : undefined },
        );
        return on_click === undefined ? content : button(content, { on_click, visible });
    },
});
