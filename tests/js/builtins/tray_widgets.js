// w.tray and its menu (builtins.md) over fake apps: an icon per shown item with its status as a
// class, hidden while there's none; the menu's header, entries, marks and submenus. Needs a
// display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, settle, test } from '../harness.js';

needs_display();

const MENU = [
    { id: 1, label: 'Mute', toggle: 'check', checked: true },
    { id: 2, label: 'Away', toggle: 'radio', checked: false, enabled: false },
    { id: 3, separator: true },
    { id: 4, label: 'More', icon: 'go-next', children: [{ id: 5, label: 'Quit' }] },
];
const CHAT = { id: ':1.5/StatusNotifierItem', title: 'Chat', icon: 'chat', has_menu: true };
const SYNC = { id: ':1.9/org/ayatana/NotificationItem/sync', title: 'Sync', status: 'passive' };

/** @param {Record<string, unknown>[]} items */
const apps = (items) => host.fake_service('tray', { items, menus: { [CHAT.id]: MENU } });

apps([]);
const { svc, w } = await import('lunebar');
const { tray_menu } = await import('lunebar:/builtins/tray_menu.js');
const { assert_frees, on_bar, opened, texts, with_class } = await import('../tree.js');

/** @typedef {import('../tree.js').Tree} Tree */

/** @param {Tree} t @returns {Tree[]} */
const buttons = (t) => with_class(t, 'item_icon');

test('an icon per shown item, its status a class; hidden while none shows', async () => {
    const tray = on_bar(w.tray());
    assert_eq(tray().visible, false, 'no items');
    apps([CHAT, SYNC]);
    await settle();
    assert_eq([tray().visible, buttons(tray()).length], [true, 2]);
    // base.css styles the icons as `.tray > button`, so it never reaches a menu's buttons.
    assert_eq(
        tray().children.map((c) => c.type),
        ['GtkButton', 'GtkButton'],
        'buttons straight in the tray',
    );
    assert_eq(with_class(tray(), 'passive').length, 1);
    // The module's pill, not one of its own inside it.
    assert_eq(tray().classes.includes('surface-panel'), false);
    assert_eq(
        tray().children.map((c) => c.tooltip),
        ['Chat\nRight-click to see its menu', 'Sync'],
    );
    apps([{ ...CHAT, status: 'attention' }, SYNC]);
    await settle();
    assert_eq(with_class(tray(), 'attention').length, 1);
    const active_only = on_bar(w.tray({ passive: false, hidden: [/^chat$/i] }));
    assert_eq(active_only().visible, false, 'both left out');
    apps([]);
    await settle();
});

test('the menu: header, check and radio marks, separator, submenu chevron', async () => {
    apps([CHAT]);
    await settle();
    const item = svc.tray.items.get()[0];
    const menu = opened(() => tray_menu(item));
    const { tree } = menu;
    assert_eq(texts(tree()).includes('Loading…'), true);
    await settle();
    assert_eq(texts(tree()), ['Chat', 'Mute', 'Away', 'More'], 'no subtitle outside a submenu');
    const toggles = with_class(tree(), 'toggle');
    assert_eq(
        toggles.map((t) => [t.classes.includes('checked'), with_class(t, 'radio').length]),
        [
            [true, 0],
            [false, 1],
        ],
    );
    assert_eq(with_class(tree(), 'lead').length, 3, 'a lead column on every entry');
    assert_eq(with_class(tree(), 'entry_separator').length, 1);
    assert_eq(with_class(tree(), 'chevron').length, 1);
    menu.dispose();
    const plain = { ...item, has_menu: { peek: () => false } };
    assert_eq(tray_menu(/** @type {any} */ (plain)), null, 'no menu');
});

test('menu pages: a submenu in place, Back, a click runs the entry; a failed read says so', async () => {
    apps([CHAT]);
    await settle();
    const item = svc.tray.items.get()[0];
    const menu = opened(() => tray_menu(item));
    await settle();
    /** @param {string} text */
    const click = (text) => {
        const entry = with_class(menu.tree(), 'entry').find((e) => texts(e).includes(text));
        const [line] = entry ? with_class(entry, 'line') : [];
        if (!line) throw new Error(`no entry ${text}`);
        host.emit(/** @type {number} a widget JS made */ (line.id), 'clicked', null);
    };
    click('More');
    await settle();
    assert_eq(texts(menu.tree()), ['Chat', 'More', 'Back', 'Quit']);
    click('Back');
    await settle();
    assert_eq(texts(menu.tree()), ['Chat', 'Mute', 'Away', 'More']);
    host.service_requests('tray');
    click('Mute');
    assert_eq(host.service_requests('tray'), [`ClickMenu { item: "${CHAT.id}", entry: 1 }`]);
    menu.dispose();
    host.fake_service('tray', { items: [CHAT], menus: {} });
    await settle();
    const failed = opened(() => tray_menu(svc.tray.items.get()[0]));
    await settle();
    const [status] = with_class(failed.tree(), 'status');
    assert_eq(
        [status.text, status.classes.includes('tone-danger')],
        ["Couldn't read the menu", true],
        'an error, not a quiet "Empty"',
    );
    failed.dispose();
    await assert_frees(() => tray_menu(svc.tray.items.get()[0]));
    await assert_frees(() => w.tray());
});

test('a long entry is cut, its full text in the tooltip', async () => {
    const long = 'Open the conversation with everyone in the project channel';
    host.fake_service('tray', { items: [CHAT], menus: { [CHAT.id]: [{ id: 1, label: long }] } });
    await settle();
    const menu = opened(() => tray_menu(svc.tray.items.get()[0]));
    await settle();
    const [entry] = with_class(menu.tree(), 'entry');
    const [title] = with_class(entry, 'title');
    const [line] = with_class(entry, 'line');
    assert_eq([title.ellipsized, line.tooltip], [true, long]);
    menu.dispose();
    apps([]);
    await settle();
});

await run();
