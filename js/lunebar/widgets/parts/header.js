// `w.header` (widgets.md, "Parts"): a dropdown's top line, an icon in a tinted box, the title
// over a subtitle, a pill (a chip, or a widget) and anything trailing (a chip, button or switch).
import { text } from '../../validate/checks.js';
import { column, row } from '../primitives/box.js';
import { icon_check, icon as icon_widget } from '../primitives/icon.js';
import { Blueprint } from '../runtime/blueprint.js';
import { define_widget } from '../runtime/define.js';
import { chip } from './chip.js';
import { child, current, text_label } from './text.js';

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
        // Text is a tinted chip; a widget is its own pill, as given (a chip with its tone).
        const pill_widget =
            pill instanceof Blueprint
                ? pill
                : pill != null && chip(pill, { variant: 'tinted', valign: 'center' });
        return row([
            icon !== undefined &&
                // A reactive icon's `null` hides it, leaving no empty slot.
                icon_widget(icon, {
                    class: 'icon',
                    valign: 'center',
                    visible: () => current(icon) != null,
                }),
            titles,
            pill_widget,
            trailing,
        ]);
    },
});
