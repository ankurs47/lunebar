// `w.header` (widgets.md, "Parts"): a dropdown's top line, an icon in a tinted box, the title
// over a subtitle, a pill (a chip, or a widget) and anything trailing (a chip, button or switch).
import { text } from '../../checks.js';
import { Blueprint } from '../blueprint.js';
import { column, row } from '../box.js';
import { define_widget } from '../define.js';
import { icon_check, icon as icon_widget } from '../icon.js';
import { is_dynamic } from '../props.js';
import { chip } from './chip.js';
import { child, text_label } from './text.js';

/** `w.header(title, { subtitle, icon, pill, trailing })`. */
export const header = define_widget('header', {
    content: [text],
    options: { subtitle: text, icon: icon_check, pill: child, trailing: child },
    fixed: ['trailing'],
    render([title], { subtitle, icon, pill, trailing }) {
        const titles = column([text_label(title, 'title'), text_label(subtitle, 'subtitle')], {
            class: 'titles',
            hexpand: true,
            valign: 'center',
        });
        // A pill of a signal is a chip, its value as a class: `.chip.Connected`. A widget is its
        // own pill, as given (a chip with its tone).
        const pill_class = is_dynamic(pill) ? [pill] : undefined;
        const pill_widget =
            pill instanceof Blueprint
                ? pill
                : pill != null && chip(pill, { class: pill_class, variant: 'tinted' });
        return row([
            icon !== undefined && icon_widget(icon, { class: 'icon', valign: 'center' }),
            titles,
            pill_widget,
            trailing,
        ]);
    },
});
