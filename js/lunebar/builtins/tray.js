// `w.tray` (builtins.md): an icon per StatusNotifierItem, in order of registration. A click
// activates the app, or opens its menu when the app says a click means the menu or has no primary
// action; a right click opens the menu (tray_menu.js), a middle click the app's other action, and
// scrolling is passed on. Hidden while there's nothing to show.
import { icon } from '../icons/icon.js';
import { report } from '../report.js';
import { Derive } from '../signal.js';
import { svc } from '../svc.js';
import { AbortError } from '../task.js';
import { row } from '../widgets/box.js';
import { button } from '../widgets/button.js';
import { dropdown, with_opener } from '../widgets/dropdown.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { boolean, fixed } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { tray_menu } from './tray_menu.js';
import { escape_markup, service_with } from './windows.js';

/**
 * @typedef {import('../svc.js').TrayItem} TrayItem
 * @typedef {import('../svc.js').TrayService} TrayService
 * @typedef {(string | RegExp)[]} Hidden
 */

/** @type {import('../widgets/props.js').Check} */
const hidden_check = (v) =>
    Array.isArray(v) && v.every((h) => typeof h === 'string' || h instanceof RegExp)
        ? null
        : "a list of items' ids, SNI ids or titles, or RegExps";

/** `w.tray({ hidden, passive, source })`. */
export const tray = builtin({
    type: 'tray',
    options: {
        hidden: fixed(hidden_check),
        passive: fixed(boolean),
        source: fixed(service_with('items')),
    },
    render({ hidden = [], passive = true, source }) {
        const t = /** @type {TrayService} */ (source ?? svc.tray);
        const shown = new Derive(() =>
            /** @type {TrayItem[]} */ (t.items.get()).filter((item) =>
                is_shown(item, hidden, passive),
            ),
        );
        return {
            child: row([each(shown, item_button)]),
            props: { visible: () => t.available.get() && shown.get().length > 0 },
        };
    },
});

/**
 * Whether `item` is on the bar: not hidden by id, SNI id or title, and not passive unless passive
 * items are shown.
 *
 * @param {TrayItem} item
 * @param {Hidden} hidden
 * @param {boolean} passive
 */
export function is_shown(item, hidden, passive) {
    if (!passive && item.status.get() === 'passive') return false;
    const names = [item.id, item.sni_id.get(), item.title.get()].filter((n) => n !== null);
    const matches = (/** @type {string | RegExp} */ h) =>
        names.some((n) => (typeof h === 'string' ? n === h : h.test(n)));
    return !hidden.some(matches);
}

/**
 * One item's icon.
 *
 * @param {TrayItem} item
 */
function item_button(item) {
    /** @type {import('../widgets/dropdown.js').Opener | null} */
    let menu = null;
    const spec = dropdown((dd) => tray_menu(item, dd), { button: 'right', class: 'tray' });
    return button(
        icon_widget(() => item.icon.get() ?? icon.app_generic, { class: 'item_icon' }),
        {
            class: {
                attention: () => item.status.get() === 'attention',
                passive: () => item.status.get() === 'passive',
            },
            tooltip: () => tooltip_of(item),
            on_click: () => click(item, () => menu?.open()),
            on_middle_click: () => item.secondary_activate(),
            on_scroll: (/** @type {'up' | 'down' | 'left' | 'right'} */ dir) => item.scroll(dir),
            dropdown: with_opener(spec, (anchor) => {
                menu = anchor;
            }),
        },
    );
}

/**
 * A click: the menu for a menu-only item, else its primary action, falling back to the menu for
 * an app without one (libappindicator's, which never say so).
 *
 * @param {TrayItem} item
 * @param {() => void} open_menu
 */
export function click(item, open_menu) {
    if (item.menu_only.peek()) return open_menu();
    item.activate().catch((/** @type {unknown} */ e) => {
        if (e instanceof AbortError) return;
        if (item.has_menu.peek()) open_menu();
        else report(e, 'the tray');
    });
}

/**
 * The item's tooltip in markup: its own text, else its title, and what the clicks do.
 *
 * @param {TrayItem} item
 */
function tooltip_of(item) {
    const text = item.tooltip.get() ?? item.title.get() ?? item.id;
    const hint = item.has_menu.get() ? ' · right-click for its menu' : '';
    return `${escape_markup(text)}${hint}`;
}
