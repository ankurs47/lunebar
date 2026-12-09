// `w.actions` and `w.menu` (widgets.md, "Behaviour widgets"): a list of things to do, such as a
// power menu. Each item is `{ label, icon, detail, tooltip, run }`; a click runs `run` (a command
// or a function) and closes the dropdown the list is in. `w.menu` is a button whose dropdown is
// the list.
import { builtin } from '../builtins/builtin.js';
import { handler, is_live_command, list_of } from '../checks.js';
import { is_plain_object } from '../config.js';
import { peek_of } from '../signal.js';
import { call } from '../task.js';
import { column, row } from './box.js';
import { button } from './button.js';
import { run_command } from './common.js';
import { each } from './each.js';
import { icon_check, icon as icon_widget } from './icon.js';
import { label } from './label.js';
import { value } from './props.js';

/**
 * @typedef {object} Action
 * @property {string} label
 * @property {unknown} [icon]
 * @property {string} [detail] shown after the label, such as `'12%'`
 * @property {string} [tooltip]
 * @property {unknown[] | (() => unknown)} run a command (its parts read when run) or a function
 * @property {unknown} [id] the key a list kept as a signal matches rows by; else `label`
 */

/** @type {import('./props.js').Check} */
const items_check = list_of(
    (i) => (is_plain_object(i) && typeof i.label === 'string' ? handler(i.run) : 'an item'),
    'a list of { label, run } items',
);

/** `w.actions(items)`. */
export const actions = builtin({
    type: 'actions',
    content: ['items'],
    options: { items: value(items_check) },
    render({ items }, _context, mount) {
        const activate = activator(mount);
        return {
            child: column([
                each(items, (/** @type {Record<string, any>} */ f) => action_button(f, activate), {
                    key: (/** @type {Action} */ i) => i.id ?? i.label,
                }),
            ]),
        };
    },
});

/**
 * What a click on an item does: runs it, then closes the dropdown the list is in. A function runs
 * under the owner of the widget the dropdown hangs from, so one that waits isn't cancelled by the
 * close.
 *
 * @param {import('./mount.js').Mount} mount
 */
export function activator(mount) {
    const owner = mount.dropdown?.anchor_owner ?? mount.owner;
    return (/** @type {Action} */ item) => {
        if (is_live_command(item.run)) return run_command(item.run, mount);
        call(owner, `w.actions '${item.label}'`, item.run);
        mount.dropdown?.close();
    };
}

/**
 * One item's button; its fields are signals, as `w.each` gives them.
 *
 * @param {Record<string, any>} f
 * @param {(item: Action) => void} activate
 */
function action_button(f, activate) {
    return button(
        row([
            icon_widget(f.icon),
            label(f.label, { xalign: 0, hexpand: true }),
            label(f.detail, { class: 'detail', xalign: 1 }),
        ]),
        {
            tooltip: f.tooltip,
            // A function field arrives as a function calling the current item's; a command as a
            // signal.
            on_click: () =>
                activate({
                    label: f.label.peek(),
                    run: peek_of(f.run),
                }),
        },
    );
}

/** `w.menu(icon, items, options)`. */
export const menu = builtin({
    type: 'menu',
    content: ['icon', 'items'],
    options: { icon: value(icon_check), items: value(items_check) },
    render({ icon, items }) {
        return { child: icon_widget(icon), props: { dropdown: actions(items) } };
    },
});
