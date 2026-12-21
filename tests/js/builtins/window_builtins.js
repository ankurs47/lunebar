// The window built-ins (builtins.md, "Compositor"): w.focused_window, w.taskbar and its app menu,
// w.urgent, and w.workspaces' app icons and `.empty`, built into a bar on DP-1 over the fake
// compositor. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, settle, test } from '../harness.js';

needs_display();

/**
 * @param {string} id
 * @param {string | null} output
 * @param {Record<string, unknown>} [fields]
 */
const ws = (id, output, fields = {}) => ({ id, index: Number(id), output, ...fields });

/**
 * @param {string} id
 * @param {string} app_id
 * @param {string | null} workspace
 * @param {string | null} output
 * @param {Record<string, unknown>} [fields]
 */
const win = (id, app_id, workspace, output, fields = {}) => ({
    id,
    title: `${app_id} ${id}`,
    app_id,
    workspace,
    output,
    ...fields,
});

const CAPS = ['workspaces', 'windows', 'window_workspaces', 'urgent', 'move_windows'];
const WORKSPACES = [
    ws('1', 'DP-1', { active: true, focused: true }),
    ws('2', 'DP-1', { name: 'web' }),
    ws('3', 'HDMI-A-1', { active: true }),
];

/** @param {Record<string, unknown>[]} windows @param {Record<string, unknown>[]} [workspaces] */
const send = (windows, workspaces = WORKSPACES) =>
    host.fake_service('compositor', { caps: CAPS, workspaces, windows });

const FOCUSED = [
    win('a', 'firefox', '1', 'DP-1', { focused: true, floating: true }),
    win('b', 'firefox', '2', 'DP-1'),
    win('c', 'foot', '3', 'HDMI-A-1', { urgent: true }),
];

// Before importing the JS layer, which reads bar.caps once.
send(FOCUSED);
host.fake_apps([
    {
        id: 'firefox',
        name: 'Firefox',
        actions: [{ id: 'private', name: 'New Private Window' }],
    },
    { id: 'foot', name: 'Foot', actions: [{ id: 'new', name: 'New window' }] },
]);
const { icon, state, svc, w } = await import('lunebar');
const { focus_next, group_windows } = await import('lunebar:/builtins/windows/taskbar.js');
const { action_icon, app_entry, app_menu } = await import('lunebar:/builtins/windows/app_menu.js');
const { windows_by_workspace } = await import('lunebar:/builtins/windows/workspaces.js');
const { fields } = await import('lunebar:/lunebar/widgets/runtime/fields.js');
const { Derive } = await import('lunebar:/lunebar/reactive/signal.js');
const {
    all_texts: texts,
    texts: shown_texts,
    assert_frees,
    has,
    on_bar,
    opened,
    with_class,
} = await import('../tree.js');

/** @typedef {import('../tree.js').Tree} Tree */

/** Every node under `t` (and `t`) of GTK type `type`. @param {Tree} t @param {string} type @returns {Tree[]} */
const all = (t, type) => [
    ...(t.type === type ? [t] : []),
    ...t.children.flatMap((c) => all(c, type)),
];

test('focused window: its icon and title, its states as classes, hidden with none', async () => {
    send(FOCUSED);
    await settle();
    const widget = on_bar(w.focused_window());
    assert_eq(texts(widget()), ['firefox a']);
    assert_eq(all(widget(), 'GtkImage').length, 1);
    assert_eq([has(widget(), 'focused_window'), has(widget(), 'floating')], [true, true]);
    assert_eq([widget().visible, has(widget(), 'fullscreen')], [true, false]);
    // Middle-click only: no hover chrome.
    assert_eq(
        [widget().tooltip, has(widget(), 'clickable')],
        ['firefox a\nMiddle-click to close it', false],
    );
    send(FOCUSED.map((x) => ({ ...x, focused: false })));
    await settle();
    assert_eq(widget().visible, false);
});

test('focused window: format, no icon, and output: own', async () => {
    send([win('c', 'foot', '3', 'HDMI-A-1', { focused: true })]);
    await settle();
    const format = (/** @type {Record<string, any>} */ x) => `[${x.app_id.get()}]`;
    const any = on_bar(w.focused_window({ format, icon: false }))();
    assert_eq([texts(any), all(any, 'GtkImage').length], [['[foot]'], 0]);
    assert_eq(on_bar(w.focused_window({ output: 'own' }))().visible, false);
});

test('focused window: a source stands in for the compositor; freeing frees it', async () => {
    const window = {
        id: 'x',
        title: state('notes'),
        app_id: state('editor'),
        output: state(null),
        focused: state(true),
        floating: state(false),
        fullscreen: state(true),
        close() {},
    };
    const source = { windows: state([window]) };
    const widget = on_bar(w.focused_window({ source, icon: false }));
    assert_eq([texts(widget()), has(widget(), 'fullscreen')], [['notes'], true]);
    window.title.set('todo');
    await settle();
    assert_eq(texts(widget()), ['todo']);
    await assert_frees(() => w.focused_window({ source }));
    await assert_frees(() => w.focused_window());
});

test('freeing a taskbar frees its icons and their app lookups', async () => {
    send(FOCUSED);
    await settle();
    await assert_frees(() => w.taskbar());
    await assert_frees(() => menu_content());
});

test('taskbar: an icon per app in order of first appearance, focus and urgency as classes', async () => {
    send([...FOCUSED, win('d', 'foot', '1', 'DP-1')]);
    await settle();
    const taskbar = on_bar(w.taskbar());
    const icons = all(taskbar(), 'GtkButton');
    assert_eq(icons.length, 2);
    // base.css styles the icons as `.taskbar > button`, so it never reaches the app menu's.
    assert_eq(taskbar().children, icons, 'buttons straight in the taskbar');
    assert_eq([has(icons[0], 'focused'), has(icons[0], 'urgent')], [true, false]);
    assert_eq([has(icons[1], 'focused'), has(icons[1], 'urgent')], [false, true]);
    assert_eq([has(icons[1], 'tone-danger'), has(icons[1], 'variant-tinted')], [true, true]);
    assert_eq([has(icons[0], 'multiple'), has(icons[1], 'multiple')], [true, true]);
    await settle();
    assert_eq(
        all(taskbar(), 'GtkButton')[0].tooltip,
        'Firefox · 2 windows\nClick to cycle its windows · right-click to see its menu',
        'named by its desktop entry once found',
    );
    assert_eq(all(on_bar(w.taskbar({ group: false }))(), 'GtkButton').length, 4);
});

test('taskbar: a window without an app id is named by its title, alone', async () => {
    send([win('a', '', '1', 'DP-1', { title: 'Untitled' })]);
    await settle();
    const [icon] = all(on_bar(w.taskbar())(), 'GtkButton');
    assert_eq(
        [icon.tooltip, has(icon, 'multiple')],
        ['Untitled\nClick to focus it · right-click to see its menu', false],
    );
});

test('taskbar: filters by this output, or by its active workspace', async () => {
    send([...FOCUSED, win('e', 'mpv', null, null)]);
    await settle();
    const count = (/** @type {any} */ filter) =>
        all(on_bar(w.taskbar({ filter, group: false }))(), 'GtkButton').length;
    // a and b on DP-1, e anywhere; on the workspace, a, and e whose workspace isn't known.
    assert_eq([count('all'), count('output'), count('workspace')], [4, 3, 2]);
});

test('taskbar: hidden with no windows', async () => {
    send([]);
    await settle();
    assert_eq(on_bar(w.taskbar())().visible, false);
});

test('grouping keeps windows without an app id apart', () => {
    const live = (/** @type {string} */ id, /** @type {string} */ app_id) => ({
        id,
        app_id: state(app_id),
    });
    const groups = group_windows(
        /** @type {any} */ ([live('1', 'x'), live('2', ''), live('3', 'x'), live('4', '')]),
        true,
    );
    assert_eq(
        groups.map((g) => [g.id, g.windows.length]),
        [
            ['x', 2],
            ['2', 1],
            ['4', 1],
        ],
    );
});

test('a click focuses the app, then its next window, wrapping round', async () => {
    send([win('a', 'x', '1', 'DP-1'), win('b', 'x', '1', 'DP-1', { focused: true })]);
    await settle();
    host.service_requests('compositor');
    const windows = svc.compositor.windows.get();
    focus_next(windows);
    focus_next([windows[0]]);
    assert_eq(host.service_requests('compositor'), ['FocusWindow("a")', 'FocusWindow("a")']);
});

/** The app menu for the firefox windows, as the dropdown makes it. */
function menu_content() {
    const app = new Derive(() => group_windows(svc.compositor.windows.get(), true)[0]);
    const here = new Derive(() => '1');
    const f = fields(app);
    return app_menu(
        f,
        app_entry(() => f.app_id.get()),
        { compositor: svc.compositor, here, can_move: true },
    );
}

/** The app menu for the firefox windows, built on its own as the dropdown builds it. */
function menu() {
    return opened(menu_content).tree;
}

test('app menu: name, count, windows with workspaces, actions and close all', async () => {
    send(FOCUSED);
    await settle();
    const tree = menu();
    await settle();
    assert_eq(shown_texts(tree()), [
        'Firefox',
        '2 windows',
        'Windows',
        'firefox a',
        '1',
        'firefox b',
        'web',
        'New window',
        'New Private Window',
        'Close all 2 windows',
    ]);
    const rows = with_class(tree(), 'window');
    assert_eq([has(rows[0], 'focused'), has(rows[1], 'focused')], [true, false]);
    const shown = (/** @type {Tree} */ t, /** @type {string} */ c) =>
        with_class(t, c).filter((x) => x.visible && x.type === 'GtkButton');
    // "Bring here" only for the window on another workspace; × on each of several.
    assert_eq(
        rows.map((r) => [shown(r, 'bring_here').length, shown(r, 'close').length]),
        [
            [0, 1],
            [1, 1],
        ],
    );
    assert_eq(has(with_class(rows[0], 'workspace')[0], 'here'), true);
    const nested = all(tree(), 'GtkButton').flatMap((b) =>
        b.children.flatMap((c) => all(c, 'GtkButton')),
    );
    assert_eq(nested.length, 0, 'no button inside another, which would take its clicks');
    send(FOCUSED.filter((x) => x.id !== 'b'));
    await settle();
    assert_eq(shown_texts(tree()).includes('Close window'), true);
    assert_eq(shown_texts(tree()).includes('Close all 1 windows'), false);
    assert_eq(shown(with_class(tree(), 'window')[0], 'close').length, 0, 'one close, not two');
});

test('app menu: a desktop action other than a new window gets a neutral icon', () => {
    assert_eq(['New window', 'New Private Window', 'Compose'].map(action_icon), [
        icon.new_window,
        icon.app_generic,
        icon.app_generic,
    ]);
});

test('app menu: the launchers follow the entry when the window changes app_id', async () => {
    send(FOCUSED);
    await settle();
    const app_id = state('firefox');
    const open = opened(() => {
        const app = new Derive(() => ({ ...group_windows(svc.compositor.windows.get(), true)[0] }));
        const f = { ...fields(app), app_id };
        return app_menu(
            f,
            app_entry(() => app_id.get()),
            {
                compositor: svc.compositor,
                here: new Derive(() => '1'),
                can_move: true,
            },
        );
    });
    await settle();
    assert_eq(shown_texts(open.tree()).includes('New Private Window'), true);
    app_id.set('foot');
    await settle();
    const after = shown_texts(open.tree());
    assert_eq([after.includes('New Private Window'), after.includes('Foot')], [false, true]);
});

test('app menu: closing all of several windows needs a second click', async () => {
    send(FOCUSED);
    await settle();
    const tree = menu();
    await settle();
    host.service_requests('compositor');
    const close_all = () => with_class(with_class(tree(), 'close_all')[0], 'line')[0];
    host.emit(Number(close_all().id), 'clicked', null);
    await settle();
    assert_eq(host.service_requests('compositor'), [], 'armed, not run');
    assert_eq(with_class(tree(), 'armed').length > 0, true);
    host.emit(Number(close_all().id), 'clicked', null);
    await settle();
    assert_eq(host.service_requests('compositor').length, 2, 'both windows closed');
});

test('urgent: unfocused urgent windows anywhere, hidden with none', async () => {
    send([...FOCUSED, win('d', 'mpv', '1', 'DP-1', { urgent: true, focused: true })]);
    await settle();
    const widget = on_bar(w.urgent());
    assert_eq([widget().visible, has(widget(), 'urgent')], [true, true]);
    // A clickable row, not a button, toned danger by its prop rather than its class name.
    assert_eq(
        [widget().type, has(widget(), 'module'), has(widget(), 'tone-danger')],
        ['GtkBox', true, true],
    );
    assert_eq(widget().tooltip, 'foot c · asking for attention\nClick to go there');
    // The alert and foot's icon; mpv has focus.
    assert_eq(all(widget(), 'GtkImage').length, 2);
    send(FOCUSED.map((x) => ({ ...x, urgent: false })));
    await settle();
    assert_eq(widget().visible, false);
    await assert_frees(() => w.urgent());
});

test('workspaces: app icons and .empty, from the windows on each', async () => {
    send([win('a', 'firefox', '1', 'DP-1'), win('b', 'foot', '1', 'DP-1')]);
    await settle();
    const widget = on_bar(w.workspaces({ apps: true }));
    const [one, two] = all(widget(), 'GtkButton');
    assert_eq([all(one, 'GtkImage').length, all(two, 'GtkImage').length], [2, 0]);
    assert_eq([has(one, 'empty'), has(two, 'empty')], [false, true]);
    // One window not on a workspace yet is left out; the others still count.
    send([win('a', 'firefox', '1', 'DP-1'), win('b', 'foot', null, 'DP-1')]);
    await settle();
    assert_eq(
        all(widget(), 'GtkButton').map((b) => [has(b, 'empty'), all(b, 'GtkImage').length]),
        [
            [false, 1],
            [true, 0],
        ],
    );
});

test('workspaces: without caps.window_workspaces, emptiness isn’t known', () => {
    assert_eq(windows_by_workspace(svc.compositor, false).get(), null);
    assert_eq(windows_by_workspace(svc.compositor, true).get() instanceof Map, true);
});

await run();
