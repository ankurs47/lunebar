// `w.empty` (widgets.md, "Parts"): what a list shows while there's nothing in it, or a spinner
// while it loads: an icon over a title and a note.
import { boolean, text } from '../../validate/checks.js';
import { column, row } from '../primitives/box.js';
import { icon_check, icon as icon_widget } from '../primitives/icon.js';
import { spinner } from '../primitives/spinner.js';
import { define_widget } from '../runtime/define.js';
import { child, current, text_label } from './text.js';

/**
 * `w.empty(icon, title, { note, loading, action })`; `action`, a widget (a button that retries or
 * sets up), goes under the note, as on a libadwaita status page.
 */
export const empty = define_widget('empty', {
    content: [icon_check, text],
    options: { note: text, loading: boolean, action: child },
    fixed: ['action'],
    render([icon, title], { note, loading = false, action }) {
        const busy = () => current(loading) === true;
        return column(
            [
                spinner(true, { halign: 'center', visible: busy }),
                icon !== undefined &&
                    icon_widget(icon, { class: 'icon', halign: 'center', visible: () => !busy() }),
                text_label(title, 'title', { xalign: 0.5, wrap: true }),
                text_label(note, 'note', { xalign: 0.5, wrap: true }),
                action != null && row([action], { class: 'action', halign: 'center' }),
            ],
            { halign: 'center' },
        );
    },
});
