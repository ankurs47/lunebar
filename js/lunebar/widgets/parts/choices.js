// `w.choices` (widgets.md, "Parts"): a button per option, the current one `.active`; a click sets
// the writable value. A power profile picker.

import { is_plain_object } from '../../core/util.js';
import { strings } from '../../validate/checks.js';
import { row } from '../primitives/box.js';
import { button } from '../primitives/button.js';
import { each } from '../primitives/each.js';
import { icon as icon_widget } from '../primitives/icon.js';
import { label } from '../primitives/label.js';
import { define_widget } from '../runtime/define.js';
import { writable } from './level.js';

/** @type {import('../../validate/checks.js').Check} */
const by_option = (v) =>
    is_plain_object(v) || typeof v === 'function' ? null : 'an object or a function of the option';

/** `w.choices(value, options, { names, icons })`. */
export const choices = define_widget('choices', {
    content: [writable, strings],
    options: { names: by_option, icons: by_option },
    fixed: [0, 'names', 'icons'],
    render([value, options], { names, icons }) {
        /** @param {string} option */
        const choice = (option) => {
            const icon = icons === undefined ? undefined : of(icons, option);
            const content = row(
                [
                    icon != null &&
                        icon_widget(
                            /** @type {import('../../icons/icon.js').IconRef | string} w.icon checks it */ (
                                icon
                            ),
                        ),
                    label(String(of(names, option) ?? option)),
                ],
                { halign: 'center' },
            );
            return button(content, {
                class: ['choice', option, { selected: () => value.get() === option }],
                on_click: () => value.set(option),
            });
        };
        return row([each(options, choice)], { homogeneous: true });
    },
});

/**
 * What `table` gives for `option`: its entry, or what it returns.
 *
 * @param {unknown} table
 * @param {string} option
 */
function of(table, option) {
    if (typeof table === 'function') return table(option);
    return is_plain_object(table) ? table[option] : undefined;
}
