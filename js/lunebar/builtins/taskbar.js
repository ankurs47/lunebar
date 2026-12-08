// `w.taskbar` (builtins.md): an icon per open app, its windows grouped by `app_id` in order of
// first appearance. A click focuses the app, or its next window when it already has focus; a right
// click opens the app menu (app_menu.js). Hidden while no app is shown.
import { caps } from '../caps.js';
import { boolean, one_of } from '../checks.js';
import { Derive } from '../signal.js';
import { svc } from '../svc.js';
import { row } from '../widgets/box.js';
import { button } from '../widgets/button.js';
import { dropdown } from '../widgets/dropdown.js';
import { each } from '../widgets/each.js';
import { fixed } from '../widgets/props.js';
import { app_entry, app_menu } from './app_menu.js';
import { builtin } from './builtin.js';
import { app_icon, escape_markup, on_output, service_with } from './windows.js';

/**
 * @typedef {import('../svc.js').Window} Window
 * @typedef {import('../svc.js').Workspace} Workspace
 * @typedef {{ id: string, app_id: string, windows: Window[] }} App an icon's windows
 * @typedef {'all' | 'output' | 'workspace'} Filter
 */

/** `w.taskbar({ group, filter, source })`. */
export const taskbar = builtin({
    type: 'taskbar',
    options: {
        group: fixed(boolean),
        filter: fixed(one_of('all', 'output', 'workspace')),
        source: fixed(service_with('windows')),
    },
    available: ({ source }) => source !== undefined || caps.windows,
    render({ group = true, filter = 'all', source }, context) {
        const compositor = source ?? svc.compositor;
        const connector = context.output?.connector ?? null;
        const here = active_workspace(compositor, connector);
        const apps = new Derive(() => {
            const all = /** @type {Window[]} */ (compositor.windows.get());
            const shown = all.filter((win) => is_shown(win, filter, connector, here.get()));
            return group_windows(shown, group);
        });
        const menu = { compositor, here, can_move: source !== undefined || caps.move_windows };
        const icon = (/** @type {Record<string, any>} */ app) => app_button(app, menu);
        return {
            child: row([each(apps, icon)]),
            props: { visible: () => apps.get().length > 0 },
        };
    },
});

/**
 * The id of the active workspace on the bar's output, or null.
 *
 * @param {Record<string, any>} compositor
 * @param {string | null} connector
 */
export function active_workspace(compositor, connector) {
    return new Derive(() => {
        const list = /** @type {Workspace[]} */ (compositor.workspaces?.get() ?? []);
        const ws = list.find((ws) => ws.active.get() && on_output(ws.output.get(), connector));
        return ws?.id ?? null;
    });
}

/**
 * Whether `filter` shows `win`. A window whose output or workspace isn't known is shown.
 *
 * @param {Window} win
 * @param {Filter} filter
 * @param {string | null} connector the bar's output
 * @param {string | null} here the active workspace on it
 */
function is_shown(win, filter, connector, here) {
    if (filter === 'all') return true;
    const workspace = win.workspace.get();
    if (filter === 'workspace' && workspace !== null && here !== null) return workspace === here;
    return on_output(win.output.get(), connector);
}

/**
 * The icons' windows: one per app in order of first appearance, or one per window.
 *
 * @param {Window[]} windows
 * @param {boolean} by_app
 * @returns {App[]}
 */
export function group_windows(windows, by_app) {
    /** @type {Map<string, App>} */
    const apps = new Map();
    for (const win of windows) {
        const app_id = win.app_id.get();
        // Windows without an app id aren't one app.
        const id = by_app && app_id !== '' ? app_id : win.id;
        const app = apps.get(id) ?? { id, app_id, windows: /** @type {Window[]} */ ([]) };
        app.windows.push(win);
        apps.set(id, app);
    }
    return [...apps.values()];
}

/**
 * Focuses the window after the focused one, or the first when none of them has focus.
 *
 * @param {Window[]} windows
 */
export function focus_next(windows) {
    const current = windows.findIndex((win) => win.focused.get());
    windows[(current + 1) % windows.length]?.focus();
}

/**
 * One app's icon, given its fields as signals (`w.each`).
 *
 * @param {Record<string, any>} app
 * @param {import('./app_menu.js').Menu} menu
 */
function app_button(app, menu) {
    const windows = /** @type {import('../signal.js').Signal} */ (app.windows);
    const any = (/** @type {string} */ field) => () =>
        windows.get().some((/** @type {Record<string, any>} */ win) => win[field].get());
    const entry = app_entry(() => app.app_id.get());
    const name = () => escape_markup(entry.get()?.name ?? app.app_id.get());
    return button(
        app_icon(() => app.app_id.get()),
        {
            class: { focused: any('focused'), urgent: any('urgent') },
            tooltip: () => `${name()} · right-click for its menu`,
            on_click: () => focus_next(windows.peek()),
            dropdown: dropdown((dd) => app_menu(app, entry, menu, dd), { button: 'right' }),
        },
    );
}
