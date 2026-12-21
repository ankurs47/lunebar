// `w.banner` (widgets.md, "Parts"): a message on the status line, the one `status:` writes
// "Loading…" and update failures to; a tone tints it, so a widget can raise a notice of its own.
import { text } from '../../validate/checks.js';
import { define_widget } from '../runtime/define.js';
import { text_label } from './text.js';

/** `w.banner(text, { tone })`. */
export const banner = define_widget('banner', {
    content: [text],
    options: {},
    render([text]) {
        return text_label(text, 'status_line', { wrap: true, xalign: 0 });
    },
});
