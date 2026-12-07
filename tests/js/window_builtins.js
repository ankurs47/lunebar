// The window built-ins (builtins.md, "Compositor"): w.focused_window, w.taskbar and its app menu,
// w.urgent, and w.workspaces' app icons and `.empty`, built into a bar on DP-1 over the fake
// compositor. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test } from './harness.js';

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

const CAPS = ['workspaces', 'windows', 'urgent', 'move_windows'];
const WORKSPACES = [
    ws('1', 'DP-1', { active: true, focused: true }),
    ws('2', 'DP-1', { name: 'web' }),
    ws('3', 'HDMI-A-1', { active: true }),
];

/** @param {Record<string, unknown>[]} windows @param {Record<string, unknown>[]} [workspaces] */
const send = (windows, workspaces = WORKSPACES) =>
    host.fake_compositor({ caps: CAPS, workspaces, windows });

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
const { state, svc, w } = await import('lunebar');
const { bar_specs, build_content } = await import('lunebar:/lunebar/bars.js');
const { focus_next, group_windows } = await import('lunebar:/lunebar/builtins/taskbar.js');
const { app_entry, app_menu } = await import('lunebar:/lunebar/builtins/app_menu.js');
const { escape_markup } = await import('lunebar:/lunebar/builtins/windows.js');
const { fields } = await import('lunebar:/lunebar/widgets/fields.js');
const { build, Mount } = await import('lunebar:/lunebar/widgets/mount.js');
const { current_owner, Owner } = await import('lunebar:/lunebar/owner.js');
const { Derive } = await import('lunebar:/lunebar/signal.js');

/** @typedef {{ type: string, classes: string[], visible: boolean, text: string | null, children: Tree[] }} Tree */

const output = { connector: 'DP-1', make: '', model: '', description: '' };

/**
 * The bar's centre section's first widget, as a tree, re-read on each call.
 *
 * @param {import('lunebar:/lunebar/widgets/blueprint.js').Blueprint} widget
 */
function on_bar(widget) {
    const [spec] = bar_specs({ main: { center: [widget] } });
    const { widget: content } = build_content(spec, output);
    return () => /** @type {Tree} */ (host.inspect(content.id)).children[1].children[0];
}

/** The text of every non-empty label under `t`, in order. @param {Tree} t @returns {string[]} */
const texts = (t) => [...(t.text ? [t.text] : []), ...t.children.flatMap(texts)];

/** Every node under `t` (and `t`) of GTK type `type`. @param {Tree} t @param {string} type @returns {Tree[]} */
const all = (t, type) => [
    ...(t.type === type ? [t] : []),
    ...t.children.flatMap((c) => all(c, type)),
];

/** @param {Tree} t @param {string} c */
const has = (t, c) => t.classes.includes(c);

/** Every node under `t` with class `c`. @param {Tree} t @param {string} c @returns {Tree[]} */
const with_class = (t, c) => [
    ...(has(t, c) ? [t] : []),
    ...t.children.flatMap((x) => with_class(x, c)),
];

test('focused window: its icon and title, its states as classes, hidden with none', async () => {
    send(FOCUSED);
    await settle();
    const widget = on_bar(w.focused_window());
    assert_eq(texts(widget()), ['firefox a']);
    assert_eq(all(widget(), 'GtkImage').length, 1);
    assert_eq([has(widget(), 'focused_window'), has(widget(), 'floating')], [true, true]);
    assert_eq([widget().visible, has(widget(), 'fullscreen')], [true, false]);
    send(FOCUSED.map((x) => ({ ...x, focused: false })));
    await settle();
    assert_eq(widget().visible, false);
});

test('focused window: format, no icon, and output: own', async () => {
    send([win('c', 'foot', '3', 'HDMI-A-1', { focused: true })]);
    await settle();
    const format = (/** @type {Record<string, any>} */ x) => `[${x.app_id}]`;
    const any = on_bar(w.focused_window({ format, icon: false }))();
    assert_eq([texts(any), all(any, 'GtkImage').length], [['[foot]'], 0]);
    assert_eq(on_bar(w.focused_window({ output: 'own' }))().visible, false);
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
    assert_eq(all(on_bar(w.taskbar({ group: false }))(), 'GtkButton').length, 4);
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
    host.compositor_commands();
    const windows = svc.compositor.windows.get();
    focus_next(windows);
    focus_next([windows[0]]);
    assert_eq(host.compositor_commands(), ['FocusWindow("a")', 'FocusWindow("a")']);
});

/**
 * The app menu for the firefox windows, built on its own as the dropdown builds it.
 *
 * @param {{ closed: number }} dd
 */
function menu(dd) {
    const owner = new Owner(current_owner());
    const app = new Derive(() => group_windows(svc.compositor.windows.get(), true)[0]);
    const here = new Derive(() => '1');
    const shared = { compositor: svc.compositor, here, can_move: true };
    const handle = /** @type {any} */ ({ close: () => dd.closed++ });
    const view = owner.run(() => {
        const f = fields(app);
        return app_menu(
            f,
            app_entry(() => f.app_id.get()),
            shared,
            handle,
        );
    });
    const widget = build(view, new Mount({ output, bar: 'main', owner }));
    return () => /** @type {Tree} */ (host.inspect(widget.id));
}

test('app menu: name, count, windows with workspaces, actions and close all', async () => {
    send(FOCUSED);
    await settle();
    const tree = menu({ closed: 0 });
    await settle();
    assert_eq(texts(tree()), [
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
    // "Bring here" only for the window on another workspace.
    assert_eq(
        rows.map((r) => with_class(r, 'bring_here').length),
        [0, 1],
    );
    assert_eq(has(with_class(rows[0], 'workspace')[0], 'here'), true);
    send(FOCUSED.filter((x) => x.id !== 'b'));
    await settle();
    assert_eq(texts(tree()).includes('Close window'), true);
});

test('urgent: unfocused urgent windows anywhere, hidden with none', async () => {
    send([...FOCUSED, win('d', 'mpv', '1', 'DP-1', { urgent: true, focused: true })]);
    await settle();
    const widget = on_bar(w.urgent());
    assert_eq([widget().visible, has(widget(), 'urgent')], [true, true]);
    // The alert and foot's icon; mpv has focus.
    assert_eq(all(widget(), 'GtkImage').length, 2);
    send(FOCUSED.map((x) => ({ ...x, urgent: false })));
    await settle();
    assert_eq(widget().visible, false);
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
    // No window with a workspace (the generic backend): emptiness isn't known.
    send([win('a', 'firefox', null, 'DP-1')]);
    await settle();
    assert_eq(with_class(widget(), 'empty').length, 0);
});

test('window titles in tooltips are escaped', () => {
    assert_eq(escape_markup(`a <b> & "c"`), 'a &#60;b&#62; &#38; &#34;c&#34;');
});

await run();
