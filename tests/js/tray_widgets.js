// w.tray and its menu (builtins.md) over fake apps: an icon per shown item with its status as a
// class, hidden while there's none; the menu's header, entries, marks and submenus. Needs a
// display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test } from './harness.js';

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
const apps = (items) => host.fake_tray({ items, menus: { [CHAT.id]: MENU } });

apps([]);
const { svc, w } = await import('lunebar');
const { bar_specs, build_content } = await import('lunebar:/lunebar/bars.js');
const { build, Mount } = await import('lunebar:/lunebar/widgets/mount.js');
const { current_owner, Owner } = await import('lunebar:/lunebar/owner.js');
const { tray_menu } = await import('lunebar:/lunebar/builtins/tray_menu.js');

/** @typedef {{ type: string, classes: string[], visible: boolean, text: string | null, children: Tree[] }} Tree */

const output = { connector: 'DP-1', make: '', model: '', description: '' };

/** @param {import('lunebar:/lunebar/widgets/blueprint.js').Blueprint} widget */
function on_bar(widget) {
    const [spec] = bar_specs({ main: { center: [widget] } });
    const { widget: content } = build_content(spec, output);
    return () => /** @type {Tree} */ (host.inspect(content.id)).children[1].children[0];
}

/** @param {Tree} t @returns {string[]} */
const texts = (t) => (t.visible ? [...(t.text ? [t.text] : []), ...t.children.flatMap(texts)] : []);

/** @param {Tree} t @param {string} c @returns {Tree[]} */
const with_class = (t, c) => [
    ...(t.classes.includes(c) ? [t] : []),
    ...t.children.flatMap((x) => with_class(x, c)),
];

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
    const owner = new Owner(current_owner());
    const dd = { close: () => {} };
    const menu = build(
        owner.run(() => /** @type {any} */ (tray_menu(item, /** @type {any} */ (dd)))),
        new Mount({ output, bar: 'main', owner }),
    );
    const tree = () => /** @type {Tree} */ (host.inspect(menu.id));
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
    owner.dispose();
    const plain = { ...item, has_menu: { peek: () => false } };
    assert_eq(tray_menu(/** @type {any} */ (plain), /** @type {any} */ (dd)), null, 'no menu');
});

await run();
