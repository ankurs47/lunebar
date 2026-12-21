// `w.taskbar` (builtins.md): an icon per open app, its windows grouped by `app_id` in order of
// first appearance. A click focuses the app, or its next window when it already has focus; a right
// click opens the app menu (app_menu.js). Hidden while no app is shown.
import { caps, check, derive, w } from '../../lunebar/api.js';
import { service_of, service_with } from '../source.js';
import { app_entry, app_menu } from './app_menu.js';
import { app_icon, on_output } from './windows.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').Window} Window
 * @typedef {import('../../lunebar/services/svc.js').Workspace} Workspace
 * @typedef {{ id: string, app_id: string, windows: Window[] }} App an icon's windows
 * @typedef {'all' | 'output' | 'workspace'} Filter
 */

/** `w.taskbar({ group, filter, source })`. */
export const taskbar = w.define('taskbar', {
    options: {
        group: check.boolean,
        filter: check.one_of('all', 'output', 'workspace'),
        source: service_with('windows'),
    },
    fixed: ['group', 'filter', 'source'],
    render(_, { group = true, filter = 'all', source }, context) {
        const compositor = service_of(source, 'compositor', ['windows']);
        if (!compositor) return null;
        const connector = context.output?.connector ?? null;
        const here = active_workspace(compositor, connector);
        const apps = derive(() => {
            const all = /** @type {Window[]} */ (compositor.windows.get());
            const shown = all.filter((win) => is_shown(win, filter, connector, here.get()));
            return group_windows(shown, group);
        });
        const menu = { compositor, here, can_move: source !== undefined || caps.move_windows };
        const icon = (/** @type {Record<string, any>} */ app) => app_button(app, menu);
        return w.strip(apps, icon, { visible: () => apps.get().length > 0 });
    },
});

/**
 * The id of the active workspace on the bar's output, or null.
 *
 * @param {Record<string, any>} compositor
 * @param {string | null} connector
 */
export function active_workspace(compositor, connector) {
    return derive(() => {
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
    const windows = /** @type {import('../../lunebar/reactive/signal.js').Signal} */ (app.windows);
    const any = (/** @type {string} */ field) => () =>
        windows.get().some((/** @type {Record<string, any>} */ win) => win[field].get());
    const entry = app_entry(() => app.app_id.get());
    const count = () => windows.get().length;
    const urgent = any('urgent');
    return w.button(
        app_icon(() => app.app_id.get()),
        {
            class: { focused: any('focused'), urgent, multiple: () => count() > 1 },
            // A tone, not a color: a full-color app icon would hide a colored glyph.
            tone: () => (urgent() ? 'danger' : null),
            variant: () => (urgent() ? 'tinted' : null),
            tooltip: {
                title: () => name_of(entry.get()?.name, app.app_id.get(), windows.get()),
                detail: () => (count() > 1 ? `${count()} windows` : null),
                hints: {
                    click: () => (count() > 1 ? 'cycle its windows' : 'focus it'),
                    right_click: 'see its menu',
                },
            },
            on_click: () => focus_next(windows.peek()),
            dropdown: w.dropdown(() => app_menu(app, entry, menu), {
                button: 'right',
                class: 'taskbar',
            }),
        },
    );
}

/**
 * An app's name: its desktop entry's, else its app id, else (a window without one) its first
 * window's title.
 *
 * @param {string | undefined} entry_name
 * @param {string} app_id
 * @param {Window[]} windows
 */
export function name_of(entry_name, app_id, windows) {
    return entry_name || app_id || windows[0]?.title.get() || 'Window';
}
