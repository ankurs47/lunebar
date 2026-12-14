// `w.empty` (widgets.md, "Parts"): what a list shows while there's nothing in it, or a spinner
// while it loads: an icon over a title and a note.
import { boolean, text } from '../../checks.js';
import { column } from '../box.js';
import { define_widget } from '../define.js';
import { icon_check, icon as icon_widget } from '../icon.js';
import { spinner } from '../spinner.js';
import { current, text_label } from './text.js';

/** `w.empty(icon, title, { note, loading })`. */
export const empty = define_widget('empty', {
    content: [icon_check, text],
    options: { note: text, loading: boolean },
    render([icon, title], { note, loading = false }) {
        const busy = () => current(loading) === true;
        return column(
            [
                spinner(true, { visible: busy }),
                icon !== undefined &&
                    icon_widget(icon, { class: 'icon', halign: 'center', visible: () => !busy() }),
                text_label(title, 'title', { xalign: 0.5 }),
                text_label(note, 'note', { xalign: 0.5 }),
            ],
            { halign: 'center' },
        );
    },
});
