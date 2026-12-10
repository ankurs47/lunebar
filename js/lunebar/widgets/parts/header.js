// `w.header` (widgets.md, "Parts"): a dropdown's top line, an icon or a text glyph, the title over
// a subtitle, a pill and anything trailing.
import { text } from '../../checks.js';
import { column, row } from '../box.js';
import { define_widget } from '../define.js';
import { icon_check, icon as icon_widget } from '../icon.js';
import { is_dynamic } from '../props.js';
import { child, text_label } from './text.js';

/** `w.header(title, { subtitle, icon, glyph, pill, trailing })`. */
export const header = define_widget('header', {
    content: [text],
    options: { subtitle: text, icon: icon_check, glyph: text, pill: text, trailing: child },
    fixed: ['trailing'],
    render([title], { subtitle, icon, glyph, pill, trailing }) {
        const titles = column([text_label(title, 'title'), text_label(subtitle, 'subtitle')], {
            class: 'titles',
            hexpand: true,
            valign: 'center',
        });
        // A pill of a signal is also its value as a class: `.pill.Connected`.
        const pill_class = is_dynamic(pill) ? ['pill', pill] : 'pill';
        return row([
            icon !== undefined && icon_widget(icon),
            text_label(glyph, 'glyph', { valign: 'center' }),
            titles,
            text_label(pill, pill_class, { valign: 'center' }),
            trailing,
        ]);
    },
});
