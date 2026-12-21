// `w.actions` and `w.menu` (widgets.md, "Behaviour widgets"): a list of things to do, such as a
// power menu. Each item is `{ label, icon, detail, tooltip, run }`; a click runs `run` (a command
// or a function) and closes the dropdown the list is in. `w.menu` is a button whose dropdown is
// the list.

import { is_plain_object } from '../../core/util.js';
import { current_owner, Owner } from '../../reactive/owner.js';
import { peek_of } from '../../reactive/signal.js';
import { call } from '../../reactive/task.js';
import { handler, is_live_command, list_of } from '../../validate/checks.js';
import { item } from '../parts/item.js';
import { text_label } from '../parts/text.js';
import { column } from '../primitives/box.js';
import { each } from '../primitives/each.js';
import { icon_check, icon as icon_widget } from '../primitives/icon.js';
import { run_command } from '../runtime/common.js';
import { define_widget } from '../runtime/define.js';
import { dropdown_of } from '../runtime/mount.js';

/**
 * @typedef {object} Action
 * @property {string} label
 * @property {unknown} [icon]
 * @property {string} [detail] shown after the label, such as `'12%'`
 * @property {string} [tooltip]
 * @property {unknown[] | (() => unknown)} run a command (its parts read when run) or a function
 * @property {unknown} [id] the key a list kept as a signal matches rows by; else `label`
 */

/** @type {import('../runtime/props.js').Check} */
const items_check = list_of(
    (i) => (is_plain_object(i) && typeof i.label === 'string' ? handler(i.run) : 'an item'),
    'a list of { label, run } items',
);

/** `w.actions(items)`. */
export const actions = define_widget('actions', {
    content: [items_check],
    options: {},
    render([items]) {
        const activate = activator(current_owner());
        return column([
            each(items, (/** @type {Record<string, any>} */ f) => action_row(f, activate), {
                key: (/** @type {Action} */ i) => i.id ?? i.label,
            }),
        ]);
    },
});

/**
 * What a click on an item does: runs it, then closes the dropdown the list is in. A function runs
 * under the owner of the widget the dropdown hangs from, so one that waits isn't cancelled by the
 * close.
 *
 * @param {Owner} owner the one the list is built under
 */
export function activator(owner) {
    const dropdown = dropdown_of(owner);
    const waits_under = dropdown?.anchor_owner ?? owner;
    return (/** @type {Action} */ item) => {
        if (is_live_command(item.run)) return run_command(item.run, dropdown);
        call(waits_under, `w.actions '${item.label}'`, item.run);
        dropdown?.close();
    };
}

/**
 * One item's row, a `w.item`; its fields are signals, as `w.each` gives them. A missing icon or
 * detail leaves no slot.
 *
 * @param {Record<string, any>} f
 * @param {(item: Action) => void} activate
 */
function action_row(f, activate) {
    return item({
        icon: () => f.icon.get() ?? null,
        title: f.label,
        trailing: text_label(f.detail, 'detail', { xalign: 1 }),
        tooltip: f.tooltip,
        // A function field arrives as a function calling the current item's; a command as a
        // signal.
        on_click: () =>
            activate({
                label: f.label.peek(),
                run: peek_of(f.run),
            }),
    });
}

/** `w.menu(icon, items, options)`. */
export const menu = define_widget('menu', {
    content: [icon_check, items_check],
    options: {},
    render([icon, items]) {
        return icon_widget(icon, { dropdown: actions(items) });
    },
});
