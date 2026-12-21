// svc.tray (services.md) over fake apps: items as live items in order, their methods sent to the
// apps, menus read whole or under an entry, and w.tray's pure decisions (which items show, what
// a click does).
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, run, settle, test } from '../harness.js';

const MENU = [
    { id: 1, label: 'Open' },
    { id: 2, separator: true },
    { id: 3, label: 'More', children: [{ id: 4, label: 'Quit' }] },
];
const STEAM = {
    id: ':1.5/StatusNotifierItem',
    sni_id: 'steam_tray',
    title: 'Steam',
    icon: 'steam',
    has_menu: true,
};
const NM = {
    id: ':1.9/org/ayatana/NotificationItem/nm',
    title: 'Network',
    status: 'passive',
    has_menu: true,
    activates: false,
};

/** @param {Record<string, unknown>[]} items */
const apps = (items) =>
    host.fake_service('tray', { items, menus: { [STEAM.id]: MENU, [NM.id]: MENU } });

apps([STEAM, NM]);
const { action, svc } = await import('lunebar');
const { click, is_shown } = await import('lunebar:/builtins/tray.js');

/** @typedef {import('lunebar:/lunebar/services/svc.js').TrayItem} TrayItem */

/** @param {string} id */
const item = (id) =>
    /** @type {TrayItem} */ (svc.tray.items.get().find((/** @type {TrayItem} */ i) => i.id === id));

test('items are live, in order of registration', async () => {
    assert_eq(
        host.service_following('tray'),
        true,
        'the host is followed for good, with no reader',
    );
    assert_eq(svc.tray.available.get(), true);
    const ids = () => svc.tray.items.get().map((/** @type {TrayItem} */ i) => i.id);
    assert_eq(ids(), [STEAM.id, NM.id]);
    const steam = item(STEAM.id);
    assert_eq(
        [steam.title.get(), steam.icon.get(), steam.status.get()],
        ['Steam', 'steam', 'active'],
    );
    apps([{ ...STEAM, status: 'attention' }, NM]);
    await settle();
    assert_eq(
        [item(STEAM.id) === steam, steam.status.get()],
        [true, 'attention'],
        'updated in place',
    );
    apps([NM]);
    await settle();
    assert_eq(ids(), [NM.id]);
    apps([STEAM, NM]);
    await settle();
});

test('methods reach the app', async () => {
    host.service_requests('tray');
    const steam = item(STEAM.id);
    await steam.activate();
    steam.secondary_activate();
    steam.scroll('down');
    steam.click_menu(4);
    await settle();
    assert_eq(host.service_requests('tray'), [
        `Activate("${STEAM.id}")`,
        `SecondaryActivate("${STEAM.id}")`,
        `Scroll { item: "${STEAM.id}", delta: 1, vertical: true }`,
        `ClickMenu { item: "${STEAM.id}", entry: 4 }`,
    ]);
    assert_eq(await item(NM.id).activate(), false, 'no primary action');
});

test('a menu is read whole, or under an entry', async () => {
    const steam = item(STEAM.id);
    const menu = await steam.menu();
    assert_eq(
        menu.map((e) => [e.id, e.label, e.separator, e.submenu]),
        [
            [1, 'Open', false, false],
            [2, '', true, false],
            [3, 'More', false, true],
        ],
    );
    assert_eq(menu[0].toggle, null);
    const sub = await steam.menu(3);
    assert_eq(
        sub.map((e) => e.label),
        ['Quit'],
    );
});

test('hidden items match by id, title or RegExp; passive ones can be left out', () => {
    const steam = item(STEAM.id);
    const nm = item(NM.id);
    assert_eq([is_shown(steam, [], true), is_shown(nm, [], true)], [true, true]);
    assert_eq(is_shown(nm, [], false), false, 'passive');
    assert_eq(is_shown(steam, ['Steam'], true), false, 'by title');
    assert_eq(is_shown(steam, ['steam_tray'], true), false, 'by SNI id');
    assert_eq(is_shown(steam, [STEAM.id], true), false, 'by id');
    assert_eq(is_shown(steam, [/^ste/i], true), false, 'by RegExp');
    assert_eq(is_shown(steam, ['steam'], true), true, 'a string matches whole');
    const sticky = /Status/g;
    assert_eq([is_shown(steam, [sticky], true), is_shown(steam, [sticky], true)], [false, false]);
});

test('a click activates, or opens the menu when the app says so or has no action', async () => {
    let opened = 0;
    const open = () => {
        opened++;
    };
    const activate = action(click);
    host.service_requests('tray');
    await activate(item(STEAM.id), open);
    assert_eq([opened, host.service_requests('tray').length], [0, 1], 'activated');
    await activate(item(NM.id), open);
    assert_eq(opened, 1, 'no primary action: the menu');
    apps([{ ...STEAM, menu_only: true }, NM]);
    await settle();
    host.service_requests('tray');
    await activate(item(STEAM.id), open);
    assert_eq([opened, host.service_requests('tray').length], [2, 0], 'menu only');
    apps([STEAM, NM]);
    await settle();
});

await run();
