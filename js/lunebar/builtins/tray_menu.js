// A tray item's menu (builtins.md, `w.tray`): its dbusmenu drawn in the bar's style, in a dropdown
// classed `tray`. The app's icon and title head it; check and radio entries, icons, separators;
// a submenu opens in place, with a row back. The entries are read when it opens (apps fill them
// then), and a submenu's again when it's opened. A click on an entry runs it and closes the menu.
import { icon } from '../icons/icon.js';
import { Derive, State } from '../signal.js';
import { AbortError } from '../task.js';
import { column, row } from '../widgets/box.js';
import { show } from '../widgets/branch.js';
import { button } from '../widgets/button.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { separator } from '../widgets/separator.js';

/**
 * @typedef {import('../svc.js').TrayItem} TrayItem
 * @typedef {import('../svc.js').TrayMenuEntry} Entry
 * @typedef {import('../signal.js').Signal} Signal
 *
 * @typedef {object} Page a menu or submenu shown
 * @property {Entry | null} entry the submenu's entry; null for the menu itself
 * @property {Entry[] | null} entries null until read
 * @property {string | null} error why they couldn't be read
 */

/** The pages of an open menu, innermost last, and what its clicks do. */
export class Pages {
    stack = new State(/** @type {Page[]} */ ([]));
    top = new Derive(() => /** @type {Page[]} */ (this.stack.get()).at(-1) ?? null);

    /**
     * @param {TrayItem} item
     * @param {() => void} close closes the menu
     */
    constructor(item, close) {
        this.item = item;
        this.close = close;
        this.open(null);
    }

    /** @returns {Page[]} */
    get pages() {
        return /** @type {Page[]} */ (this.stack.peek());
    }

    /**
     * Shows the menu (`entry` null) or a submenu, with the entries known so far, and reads them.
     *
     * @param {Entry | null} entry
     */
    open(entry) {
        const known = entry && entry.children.length > 0 ? entry.children : null;
        /** @type {Page} */
        const page = { entry, entries: known, error: null };
        this.stack.set([...this.pages, page]);
        // Dropped when the page was left (Back) before its entries came.
        const settle = (/** @type {Partial<Page>} */ change) => {
            if (!this.pages.includes(page)) return;
            this.stack.set(this.pages.map((p) => (p === page ? { ...p, ...change } : p)));
        };
        this.item.menu(entry?.id ?? 0).then(
            (entries) => settle({ entries }),
            (/** @type {unknown} */ e) => {
                if (e instanceof AbortError) return;
                // Keep what was known: an app may fill a submenu without answering for it.
                if (known === null) settle({ entries: [], error: "Couldn't read the menu" });
            },
        );
    }

    back() {
        this.stack.set(this.pages.slice(0, -1));
    }

    /**
     * An entry's click: into its submenu, or run it and close.
     *
     * @param {Entry} entry
     */
    choose(entry) {
        if (entry.submenu) return this.open(entry);
        this.item.click_menu(entry.id);
        this.close();
    }
}

/**
 * The menu of `item`; nothing when it has none.
 *
 * @param {TrayItem} item
 * @param {import('../widgets/dropdown.js').Handle} dd
 */
export function tray_menu(item, dd) {
    if (!item.has_menu.peek()) return null;
    const pages = new Pages(item, () => dd.close());
    const rows = new Derive(() => {
        const page = /** @type {Page | null} */ (pages.top.get());
        const parent = page?.entry?.id ?? 0;
        // A row is built for its structure, so a change to it is a new row.
        const key = (/** @type {Entry} */ e) =>
            `${parent}/${e.id}/${e.separator}/${e.toggle ?? ''}/${e.submenu}`;
        return (page?.entries ?? []).map((e) => ({ ...e, key: key(e) }));
    });
    const entry = (/** @type {unknown} */ _, /** @type {Signal} */ e) => entry_row(e, pages);
    const status = () => status_of(/** @type {Page | null} */ (pages.top.get()));
    return column(
        [
            header(item, pages.top),
            show(() => pages.stack.get().length > 1, back_row(pages)),
            label(status, { class: 'status', xalign: 0, visible: () => status() !== '' }),
            column([each(rows, entry, { key: 'key' })], { class: 'entries' }),
        ],
        { class: 'tray_menu' },
    );
}

/**
 * What the menu says instead of entries: loading, an error, empty, or nothing.
 *
 * @param {Page | null} page
 */
function status_of(page) {
    if (page?.error) return page.error;
    if (page?.entries == null) return 'Loading…';
    return page.entries.length > 0 ? '' : 'Empty';
}

/**
 * The app's icon and title, and the open submenu's name.
 *
 * @param {TrayItem} item
 * @param {Signal} top
 */
function header(item, top) {
    const title = () => item.title.get() ?? item.id;
    const subtitle = () => /** @type {Page | null} */ (top.get())?.entry?.label ?? 'Tray';
    return row(
        [
            icon_widget(() => item.icon.get() ?? icon.app_generic, { class: 'app_icon' }),
            column([
                label(title, { class: 'title', xalign: 0, max_chars: 40 }),
                label(subtitle, { class: 'subtitle', xalign: 0 }),
            ]),
        ],
        { class: 'header' },
    );
}

/** @param {Pages} pages */
function back_row(pages) {
    return button([icon_widget(icon.chevron_left), label('Back', { xalign: 0 })], {
        class: 'entry back',
        on_click: () => pages.back(),
    });
}

/**
 * One entry: a separator, or a button with its mark, icon, label and, for a submenu, a chevron.
 *
 * @param {Signal} signal the entry, as `w.each` gives it
 * @param {Pages} pages
 */
function entry_row(signal, pages) {
    const entry = /** @type {Entry} */ (signal.peek());
    if (entry.separator) return separator({ class: 'entry_separator' });
    const now = () => /** @type {Entry} */ (signal.get());
    // Always there for a toggle, so checked and unchecked labels line up; CSS hides it unchecked.
    const mark = icon_widget(icon.check, {
        class: { mark: true, radio: entry.toggle === 'radio', checked: () => now().checked },
    });
    const entry_icon = icon_widget(() => now().icon, {
        class: 'entry_icon',
        visible: () => now().icon !== null,
    });
    return button(
        [
            ...(entry.toggle ? [mark] : []),
            entry_icon,
            label(() => now().label, { xalign: 0, hexpand: true }),
            ...(entry.submenu ? [icon_widget(icon.chevron_right, { class: 'chevron' })] : []),
        ],
        {
            class: { entry: true, toggle: entry.toggle !== null, submenu: entry.submenu },
            sensitive: () => now().enabled,
            on_click: () => pages.choose(/** @type {Entry} */ (signal.peek())),
        },
    );
}
