// `w.workspaces` (builtins.md): a button per workspace on the bar's output, labelled with its name,
// else its index, optionally followed by its windows' app icons; a click focuses it, scrolling
// steps through the output's workspaces. Each button keeps its identity by workspace id, so CSS
// transitions on `.selected` run.
import { caps, check, derive, w } from '../../lunebar/api.js';
import { service_of, service_with } from '../source.js';
import { app_icon, on_output } from './windows.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').Workspace} Workspace
 * @typedef {import('../../lunebar/services/svc.js').Window} Window
 * @typedef {import('../../lunebar/reactive/signal.js').Signal<Map<string, Window[]> | null>} ByWorkspace
 */

/** `w.workspaces({ output, format, apps, scroll, source })`. */
export const workspaces = w.define('workspaces', {
    options: {
        output: check.one_of('own', 'all'),
        format: check.callback,
        apps: check.boolean,
        scroll: check.boolean,
        source: service_with('workspaces'),
    },
    fixed: ['output', 'format', 'apps', 'scroll', 'source'],
    render(_, { output = 'own', format, apps = false, scroll = true, source }, context) {
        const compositor = service_of(source, 'compositor', ['workspaces']);
        if (!compositor) return null;
        const connector = context.output?.connector ?? null;
        const own = derive(() =>
            /** @type {Workspace[]} */ (compositor.workspaces.get()).filter((ws) =>
                on_output(ws.output.get(), connector),
            ),
        );
        const shown = output === 'all' ? compositor.workspaces : own;
        const known = source !== undefined || (caps.windows && caps.window_workspaces);
        const windows = windows_by_workspace(compositor, known);
        const slot = (/** @type {Workspace} */ ws) => workspace_button(ws, format, apps, windows);
        const on_scroll = (/** @type {string} */ dir) => step(own.peek(), dir);
        return w.strip(shown, slot, scroll ? { on_scroll } : {});
    },
});

/**
 * Each workspace's windows by its id, or null when the backend doesn't say which workspace a window
 * is on (`caps.window_workspaces`). A window not placed yet is left out.
 *
 * @param {Record<string, any>} compositor
 * @param {boolean} known
 * @returns {ByWorkspace}
 */
export function windows_by_workspace(compositor, known) {
    return derive(() => {
        if (!known || !compositor.windows) return null;
        /** @type {Map<string, Window[]>} */
        const by_id = new Map();
        for (const win of /** @type {Window[]} */ (compositor.windows.get())) {
            const id = win.workspace.get();
            if (id === null) continue;
            const mine = by_id.get(id) ?? [];
            mine.push(win);
            by_id.set(id, mine);
        }
        return by_id;
    });
}

/**
 * One workspace's button.
 *
 * @param {Workspace} ws
 * @param {((ws: Workspace) => string | number | null) | undefined} format given the live
 *   workspace
 * @param {boolean} apps whether its windows' app icons follow the label
 * @param {ByWorkspace} windows by workspace id, or null
 */
function workspace_button(ws, format, apps, windows) {
    const own = () => ws.name.get() ?? String(ws.index.get());
    const text = format ? () => format(ws) : own;
    const mine = derive(() => windows.get()?.get(ws.id) ?? []);
    const icon = (/** @type {Window} */ win) => app_icon(() => win.app_id.get());
    const empty = () => windows.get() !== null && mine.get().length === 0;
    return w.button([w.label(text), ...(apps ? [w.each(mine, icon)] : [])], {
        class: {
            workspace: true,
            selected: ws.active,
            focused: ws.focused,
            urgent: ws.urgent,
            empty,
        },
        // The active and urgent ones speak up; the rest read dim, an empty one fainter.
        emphasis: () => (ws.active.get() || ws.urgent.get() ? null : empty() ? 'faint' : 'dim'),
        tooltip: {
            // A format may give nothing: the tooltip still names the workspace.
            title: () => `Workspace ${text() || own()}`,
            detail: () => detail_of(ws, windows.get() === null ? null : mine.get().length),
            hints: { click: () => (ws.active.get() ? null : 'go there') },
        },
        on_click: () => ws.focus(),
    });
}

/**
 * A workspace's tooltip detail: urgent, its window count where known.
 *
 * @param {Workspace} ws
 * @param {number | null} count its windows, null where the backend doesn't say
 */
function detail_of(ws, count) {
    const windows = count === null ? null : count === 1 ? '1 window' : `${count || 'no'} windows`;
    return [ws.urgent.get() && 'urgent', windows].filter(Boolean).join(', ') || null;
}

/**
 * Focuses the workspace after the active one (`down`, `right`, as Niri stacks them) or before it,
 * stopping at the ends.
 *
 * @param {Workspace[]} list the output's workspaces, in order
 * @param {string} dir
 */
export function step(list, dir) {
    const active = list.findIndex((ws) => ws.active.peek());
    if (active < 0) return;
    const next = list[active + (dir === 'down' || dir === 'right' ? 1 : -1)];
    next?.focus();
}
