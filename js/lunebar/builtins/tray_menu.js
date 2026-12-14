// A tray item's menu (builtins.md, `w.tray`): its dbusmenu drawn in the bar's style, in a dropdown
// classed `tray`. The app's icon and title head it; check and radio entries, icons, separators;
// a submenu opens in place, with a row back. The entries are read when it opens (apps fill them
// then), and a submenu's again when it's opened. A click on an entry runs it and closes the menu.
import { derive, dropdown, icon, state, w } from '../index.js';

/**
 * @typedef {import('../svc.js').TrayItem} TrayItem
 * @typedef {import('../svc.js').TrayMenuEntry} Entry
 * @typedef {import('../signal.js').Signal} Signal
 *
 * @typedef {object} Read a page's entries as read: the submenu's entry, null for the menu itself
 * @property {Entry | null} entry
 * @property {Entry[]} entries
 */

/**
 * The menu of `item`; nothing when it has none.
 *
 * @param {TrayItem} item
 */
export function tray_menu(item) {
    if (!item.has_menu.peek()) return null;
    // The submenus opened, innermost last.
    const path = state(/** @type {Entry[]} */ ([]));
    const top = derive(() => path.get().at(-1) ?? null);
    const read = read_page(item, top);
    const entries = derive(() => shown(top.get(), read.get()));
    const choose = (/** @type {Entry} */ entry) => {
        if (entry.submenu) return path.set([...path.peek(), entry]);
        item.click_menu(entry.id);
        dropdown.close();
    };
    // A row is built for its structure, so a change to it is a new row.
    const key = (/** @type {Entry} */ e) =>
        [top.peek()?.id ?? 0, e.id, e.separator, e.toggle ?? '', e.submenu].join('/');
    // Without a mark or an icon on any entry, the labels needn't leave room for one.
    const leads = () => !(entries.get() ?? []).every((e) => e.toggle === null && e.icon === null);
    const entry = (/** @type {unknown} */ _, /** @type {Signal} */ e) =>
        entry_row(e, choose, leads);
    const status = () => status_of(entries.get(), read.error.get());
    const back = () => path.set(path.peek().slice(0, -1));
    return w.column(
        [
            w.header(() => item.title.get() ?? item.id, {
                subtitle: () => top.get()?.label ?? null,
                icon: () => item.icon.get() ?? icon.app_generic,
            }),
            w.section(null, [
                w.show(() => path.get().length > 0, back_row(back)),
                w.label(status, {
                    xalign: 0,
                    emphasis: 'muted',
                    visible: () => status() !== '',
                }),
                w.column([w.each(() => entries.get() ?? [], entry, { key })], { spacing: 4 }),
            ]),
        ],
        { class: 'tray_menu', spacing: 8, min_width: 240 },
    );
}

/**
 * The page on top, read as it changes: an async derive, re-run for each page.
 *
 * @param {TrayItem} item
 * @param {Signal} top the submenu's entry, or null for the menu
 */
function read_page(item, top) {
    return derive(
        function* () {
            const entry = /** @type {Entry | null} */ (top.get());
            try {
                return { entry, entries: /** @type {Entry[]} */ (yield item.menu(entry?.id ?? 0)) };
            } catch (e) {
                // Keep what's known: an app may fill a submenu without answering for it.
                if (entry && entry.children.length > 0) return { entry, entries: entry.children };
                throw e;
            }
        },
        { init: /** @type {Read | null} */ (null) },
    );
}

/**
 * The entries to show on `top`: as read for it, else the children its entry came with while it's
 * read; null while there's nothing yet.
 *
 * @param {Entry | null} top
 * @param {Read | null} read
 * @returns {Entry[] | null}
 */
function shown(top, read) {
    if (read && read.entry === top) return read.entries;
    return top && top.children.length > 0 ? top.children : null;
}

/**
 * What the menu says instead of entries: loading, an error, empty, or nothing.
 *
 * @param {Entry[] | null} entries
 * @param {unknown} error the last read's failure
 */
function status_of(entries, error) {
    if (entries === null) return error ? "Couldn't read the menu" : 'Loading…';
    return entries.length > 0 ? '' : 'Empty';
}

/** @param {() => void} back */
function back_row(back) {
    return w.button(
        w.row([w.icon(icon.chevron_left, { class: 'lead', min_width: 16 }), w.label('Back')], {
            spacing: 10,
        }),
        { class: ['entry', 'back'], emphasis: 'dim', on_click: back },
    );
}

/**
 * One entry: a separator, or a button with its lead (a toggle's mark, else its icon), label and,
 * for a submenu, a chevron. The checked entry's label reads strong, its marks the accent.
 *
 * @param {Signal} signal the entry, as `w.each` gives it
 * @param {(entry: Entry) => void} choose
 * @param {() => boolean} leads whether the page's rows have a lead column
 */
function entry_row(signal, choose, leads) {
    const entry = /** @type {Entry} */ (signal.peek());
    if (entry.separator) return w.separator({ class: 'entry_separator' });
    const now = () => /** @type {Entry} */ (signal.get());
    return w.button(
        w.row(
            [
                lead(entry, now, leads),
                w.label(() => now().label, {
                    xalign: 0,
                    hexpand: true,
                    emphasis: () => (now().checked ? 'strong' : null),
                }),
                ...(entry.submenu
                    ? [
                          w.icon(icon.chevron_right, {
                              class: 'chevron',
                              size: 'sm',
                              emphasis: 'muted',
                          }),
                      ]
                    : []),
            ],
            { spacing: 10 },
        ),
        {
            class: {
                entry: true,
                toggle: entry.toggle !== null,
                checked: () => now().checked,
                submenu: entry.submenu,
            },
            sensitive: () => now().enabled,
            on_click: () => choose(/** @type {Entry} */ (signal.peek())),
        },
    );
}

/**
 * The column before an entry's label, the same width on every row so labels line up: a check
 * (empty while unchecked, its room kept), a radio's dot, or the entry's icon.
 *
 * @param {Entry} entry
 * @param {() => Entry} now
 * @param {() => boolean} visible
 */
function lead(entry, now, visible) {
    if (entry.toggle === 'radio') {
        const mark = () => (now().checked ? icon.radio_on : icon.radio_off);
        return w.icon(mark, {
            class: ['lead', 'mark', 'radio'],
            min_width: 16,
            tone: () => (now().checked ? 'accent' : null),
            emphasis: () => (now().checked ? null : 'muted'),
            visible,
        });
    }
    if (entry.toggle === 'check') {
        return w.icon(() => (now().checked ? icon.check : null), {
            class: ['lead', 'mark'],
            min_width: 16,
            tone: 'accent',
            visible,
        });
    }
    return w.icon(() => now().icon, { class: ['lead', 'entry_icon'], min_width: 16, visible });
}
