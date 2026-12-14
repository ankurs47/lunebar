// `w.tray` (builtins.md): an icon per StatusNotifierItem, in order of registration. A click
// activates the app, or opens its menu when the app says a click means the menu or has no primary
// action; a right click opens the menu (tray_menu.js), a middle click the app's other action, and
// scrolling is passed on. Hidden while there's nothing to show.

import { action, check, derive, icon, w } from '../index.js';
import { service_of, service_with } from './source.js';
import { tray_menu } from './tray_menu.js';

/**
 * @typedef {import('../svc.js').TrayItem} TrayItem
 * @typedef {import('../svc.js').TrayService} TrayService
 * @typedef {(string | RegExp)[]} Hidden
 */

/** @param {unknown} h */
const hidden_one = (h) =>
    typeof h === 'string' || h instanceof RegExp
        ? null
        : "an item's id, SNI id or title, or a RegExp";

/** `w.tray({ hidden, passive, source })`. */
export const tray = w.define('tray', {
    options: {
        hidden: check.list_of(hidden_one),
        passive: check.boolean,
        source: service_with('items'),
    },
    fixed: ['hidden', 'passive', 'source'],
    render(_, { hidden = [], passive = true, source }) {
        const t = /** @type {TrayService} */ (service_of(source, 'tray'));
        const shown = derive(() =>
            /** @type {TrayItem[]} */ (t.items.get()).filter((item) =>
                is_shown(item, hidden, passive),
            ),
        );
        // The icons together on a soft pill, so they read as one group wherever the tray sits.
        return w.strip(shown, item_button, {
            surface: 'panel',
            visible: () => t.available.get() && shown.get().length > 0,
        });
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
    const activate = action(click);
    return w.button(
        w.icon(() => item.icon.get() ?? icon.app_generic, { class: 'item_icon' }),
        {
            class: {
                attention: () => item.status.get() === 'attention',
                passive: () => item.status.get() === 'passive',
            },
            // Needing attention reads accent; a passive item reads quiet.
            tone: () => (item.status.get() === 'attention' ? 'accent' : null),
            variant: () => (item.status.get() === 'attention' ? 'tinted' : null),
            emphasis: () => (item.status.get() === 'passive' ? 'faint' : null),
            tooltip: () => tooltip_of(item),
            on_click: (/** @type {{ dropdown?: { open: () => void } }} */ self) =>
                activate(item, () => self.dropdown?.open()),
            on_middle_click: () => item.secondary_activate(),
            on_scroll: (/** @type {'up' | 'down' | 'left' | 'right'} */ dir) => item.scroll(dir),
            dropdown: w.dropdown(() => tray_menu(item), { button: 'right', class: 'tray' }),
        },
    );
}

/**
 * A click: the menu for a menu-only item, else its primary action, or the menu for an app without
 * one (libappindicator's, which never say so).
 *
 * @param {TrayItem} item
 * @param {() => void} open_menu
 * @returns {Generator<Promise<boolean>, void, boolean>}
 */
export function* click(item, open_menu) {
    if (item.menu_only.peek()) return open_menu();
    const had_action = yield item.activate();
    if (!had_action && item.has_menu.peek()) open_menu();
}

/**
 * The item's tooltip: its own text, else its title, and what the clicks do.
 *
 * @param {TrayItem} item
 */
function tooltip_of(item) {
    const text = item.tooltip.get() ?? item.title.get() ?? item.id;
    const hint = item.has_menu.get() ? ' · right-click for its menu' : '';
    return `${text}${hint}`;
}
