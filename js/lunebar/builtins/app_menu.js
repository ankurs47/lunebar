// The taskbar's `app_menu` dropdown (builtins.md, `w.taskbar`): the app's name and window count;
// its windows, each with its workspace, "bring here" and ×; "New window" and the app's desktop
// actions; closing all its windows. It goes with its icon, so it closes when the app's last
// window does.
import { apps, derive, dropdown, icon, w } from '../index.js';
import { title_of } from './windows.js';

/**
 * @typedef {import('../svc.js').Window} Window
 * @typedef {import('../svc.js').Workspace} Workspace
 * @typedef {import('../apps.js').App} Entry
 * @typedef {import('../signal.js').Signal} Signal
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
    const window_row = (/** @type {Window} */ win) => window_item(win, menu);
    return w.column(
        [
            header(app, entry),
            w.section('Windows', [w.column([w.each(windows, window_row)], { spacing: 4 })]),
            w.section(null, [
                w.show(entry, (/** @type {unknown} */ _, /** @type {Signal} */ s) =>
                    launchers(s.peek()),
                ),
                close_all(windows),
            ]),
        ],
        { class: 'app_menu', spacing: 8, min_width: 280 },
    );
}

/**
 * The app's icon, name and window count.
 *
 * @param {Record<string, any>} app
 * @param {Signal} entry
 */
function header(app, entry) {
    const count = () => {
        const n = app.windows.get().length;
        return `${n} window${n === 1 ? '' : 's'}`;
    };
    return w.header(() => entry.get()?.name ?? app.app_id.get(), {
        subtitle: count,
        icon: () => icon.app(app.app_id.get()),
    });
}

/**
 * One window: its title and workspace, which focuses it; "bring here"; ×. The focused one is the
 * one selected state, its title strong; the others read dim. The buttons stay quiet.
 *
 * @param {Window} win
 * @param {Menu} menu
 */
function window_item(win, { compositor, here, can_move }) {
    const workspace = derive(() => {
        const list = /** @type {Workspace[]} */ (compositor.workspaces?.get() ?? []);
        return list.find((ws) => ws.id === win.workspace.get()) ?? null;
    });
    const is_here = () => win.workspace.get() !== null && win.workspace.get() === here.get();
    const chip = () => {
        const ws = workspace.get();
        return ws ? (ws.name.get() ?? String(ws.index.get())) : null;
    };
    const bring = () => {
        const target = here.peek();
        if (target !== null) win.move_to(target);
        dropdown.close();
    };
    return w.row(
        [
            w.item({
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
            }),
            w.show(
                () => can_move && here.get() !== null && !is_here(),
                w.button(w.icon(icon.bring_here), {
                    class: 'bring_here',
                    emphasis: 'muted',
                    tooltip: 'Bring to this workspace',
                    on_click: bring,
                }),
            ),
            w.button(w.icon(icon.close), {
                class: 'close',
                emphasis: 'muted',
                tooltip: 'Close window',
                on_click: () => win.close(),
            }),
        ],
        { class: { window: true, focused: win.focused } },
    );
}

/**
 * "New window", unless the app has its own, and the app's desktop actions.
 *
 * @param {Entry} entry
 */
function launchers(entry) {
    const own_new_window = entry.actions.some((a) => NEW_WINDOW.test(a.name));
    const action = (/** @type {string} */ title, /** @type {() => void} */ run) =>
        w.item({
            icon: icon.new_window,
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
 * "Close window", or "Close all *n* windows": reads danger, as it closes things.
 *
 * @param {Signal} windows
 */
function close_all(windows) {
    const title = () => {
        const n = windows.get().length;
        return n === 1 ? 'Close window' : `Close all ${n} windows`;
    };
    return w.item({
        icon: icon.close,
        title,
        tone: 'danger',
        class: ['action', 'close_all'],
        on_click: () => {
            for (const win of /** @type {Window[]} */ (windows.peek())) win.close();
            dropdown.close();
        },
    });
}
