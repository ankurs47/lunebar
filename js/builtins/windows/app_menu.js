// The taskbar's `app_menu` dropdown (builtins.md, `w.taskbar`): the app's name and window count;
// its windows, each with its workspace, "bring here" and ×; "New window" and the app's desktop
// actions; closing all its windows. It goes with its icon, so it closes when the app's last
// window does.
import { apps, derive, dropdown, icon, w } from '../../lunebar/api.js';
import { title_of } from './windows.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').Window} Window
 * @typedef {import('../../lunebar/services/svc.js').Workspace} Workspace
 * @typedef {import('../../lunebar/io/apps.js').App} Entry
 * @typedef {import('../../lunebar/reactive/signal.js').Signal} Signal
 *
 * @typedef {object} Menu what every app's menu on a bar shares
 * @property {Record<string, any>} compositor the service the windows come from
 * @property {Signal} here the id of the bar's output's active workspace
 * @property {boolean} can_move windows can be moved: "bring here"
 */

/** An app's own action that replaces the plain "New window". */
const NEW_WINDOW = /^new window$/i;

/**
 * The desktop entry of the app `app_id` names once it's found, null until then and when there is
 * none; looked up again when the id changes (a window can set it after it opens).
 *
 * @param {() => string} app_id
 * @returns {Signal}
 */
export function app_entry(app_id) {
    return derive(
        function* () {
            const id = app_id();
            if (id === '') return null;
            return /** @type {Entry | null} */ (yield apps.lookup(id));
        },
        { init: null },
    );
}

/**
 * The menu of `app`, given its fields as signals (`w.each`).
 *
 * @param {Record<string, any>} app
 * @param {Signal} entry its desktop entry
 * @param {Menu} menu
 */
export function app_menu(app, entry, menu) {
    const windows = /** @type {Signal} */ (app.windows);
    const several = () => windows.get().length > 1;
    const window_row = (/** @type {Window} */ win) => window_item(win, menu, several);
    const count = () => {
        const n = windows.get().length;
        return `${n} window${n === 1 ? '' : 's'}`;
    };
    return w.panel({
        class: 'app_menu',
        title: () => entry.get()?.name ?? app.app_id.get(),
        subtitle: count,
        icon: () => icon.app(app.app_id.get()),
        body: [
            w.section('Windows', [w.each(windows, window_row)]),
            w.section(null, [
                // Keyed on the entry's id, so another app's entry (the window's app_id changed)
                // rebuilds the launchers; `show` would keep the first one's.
                w.match(
                    () => entry.get()?.id ?? null,
                    {},
                    () => (entry.peek() ? launchers(entry.peek()) : null),
                ),
                ...close_all(windows, several),
            ]),
        ],
    });
}

/**
 * One window: its title and workspace, which focuses it; "bring here"; × while the app has
 * several (one window's is "Close window" below). The focused one is the one selected state, its
 * title strong; the others read dim.
 *
 * @param {Window} win
 * @param {Menu} menu
 * @param {() => boolean} several
 */
function window_item(win, menu, several) {
    const { chip, is_here } = window_place(win, menu);
    // The icon buttons are the item's siblings: a button inside its button would take its clicks.
    return w.row(
        [
            window_button(win, chip, is_here),
            bring_button(win, menu, is_here),
            w.icon_button(icon.close, {
                class: 'close',
                emphasis: 'muted',
                tooltip: 'Close window',
                visible: several,
                on_click: () => win.close(),
            }),
        ],
        { class: { window: true, focused: win.focused }, gap: 'xs' },
    );
}

/**
 * Where `win` is: the name of its workspace, and whether that's the one the menu is on.
 *
 * @param {Window} win
 * @param {Menu} menu
 */
function window_place(win, { compositor, here }) {
    const workspace = derive(() => {
        const list = /** @type {Workspace[]} */ (compositor.workspaces?.get() ?? []);
        return list.find((ws) => ws.id === win.workspace.get()) ?? null;
    });
    const is_here = () => win.workspace.get() !== null && win.workspace.get() === here.get();
    const chip = () => {
        const ws = workspace.get();
        return ws ? (ws.name.get() ?? String(ws.index.get())) : null;
    };
    return { chip, is_here };
}

/**
 * The window's title and workspace chip, which focuses it.
 *
 * @param {Window} win
 * @param {() => string | null} chip
 * @param {() => boolean} is_here
 */
function window_button(win, chip, is_here) {
    return w.item({
        title: () => title_of(win),
        trailing: w.chip(chip, {
            class: { workspace: true, here: is_here },
            size: 'sm',
            tone: () => (is_here() ? 'accent' : null),
            emphasis: () => (is_here() ? null : 'muted'),
        }),
        selected: win.focused,
        emphasis: () => (win.focused.get() ? 'strong' : 'dim'),
        hexpand: true,
        on_click: () => {
            win.focus();
            dropdown.close();
        },
    });
}

/**
 * Moves `win` to the workspace the menu is on, shown while it's elsewhere.
 *
 * @param {Window} win
 * @param {Menu} menu
 * @param {() => boolean} is_here
 */
function bring_button(win, { here, can_move }, is_here) {
    return w.icon_button(icon.bring_here, {
        class: 'bring_here',
        emphasis: 'muted',
        tooltip: 'Bring to this workspace',
        visible: () => can_move && here.get() !== null && !is_here(),
        on_click: () => {
            const target = here.peek();
            if (target !== null) win.move_to(target);
            dropdown.close();
        },
    });
}

/**
 * "New window", unless the app has its own, and the app's desktop actions.
 *
 * @param {Entry} entry
 */
function launchers(entry) {
    const own_new_window = entry.actions.some((a) => NEW_WINDOW.test(a.name));
    /** @param {string} title @param {() => void} run */
    const action = (title, run) =>
        w.item({
            icon: action_icon(title),
            title,
            class: 'action',
            on_click: () => {
                run();
                dropdown.close();
            },
        });
    return w.column([
        ...(own_new_window ? [] : [action('New window', () => entry.launch())]),
        ...entry.actions.map((a) => action(a.name, () => entry.launch_action(a.id))),
    ]);
}

/**
 * An action's icon: a new window's the new-window one, any other a neutral one.
 *
 * @param {string} title
 */
export function action_icon(title) {
    return NEW_WINDOW.test(title) ? icon.new_window : icon.app_generic;
}

/**
 * "Close window", or "Close all *n* windows" on a second click: reads danger, as it closes
 * things.
 *
 * @param {Signal} windows
 * @param {() => boolean} several
 */
function close_all(windows, several) {
    const run = () => {
        for (const win of /** @type {Window[]} */ (windows.peek())) win.close();
        dropdown.close();
    };
    const common = { icon: icon.close, tone: 'danger', on_click: run };
    return [
        w.item({
            ...common,
            title: 'Close window',
            class: ['action', 'close_one'],
            visible: () => !several(),
        }),
        w.item({
            ...common,
            title: () => `Close all ${windows.get().length} windows`,
            class: ['action', 'close_all'],
            visible: several,
            confirm: 'Click again to close them all',
        }),
    ];
}
