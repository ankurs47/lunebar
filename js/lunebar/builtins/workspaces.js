// `w.workspaces` (builtins.md): a button per workspace on the bar's output, labelled with its name,
// else its index, optionally followed by its windows' app icons; a click focuses it, scrolling
// steps through the output's workspaces. Each button keeps its identity by workspace id, so CSS
// transitions on `.active` run.
import { caps } from '../caps.js';
import { boolean, callback, one_of } from '../checks.js';
import { plain } from '../service.js';
import { Derive } from '../signal.js';
import { svc } from '../svc.js';
import { row } from '../widgets/box.js';
import { button } from '../widgets/button.js';
import { scroll_sign } from '../widgets/common.js';
import { each } from '../widgets/each.js';
import { label } from '../widgets/label.js';
import { fixed } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { app_icon, on_output, service_with } from './windows.js';

/**
 * @typedef {import('../svc.js').Workspace} Workspace
 * @typedef {import('../svc.js').Window} Window
 */

/** `w.workspaces({ output, format, apps, scroll, source })`. */
export const workspaces = builtin({
    type: 'workspaces',
    options: {
        output: fixed(one_of('own', 'all')),
        format: fixed(callback),
        apps: fixed(boolean),
        scroll: fixed(boolean),
        source: fixed(service_with('workspaces')),
    },
    available: ({ source }) => source !== undefined || caps.workspaces,
    render({ output = 'own', format, apps = false, scroll = true, source }, context) {
        const compositor = source ?? svc.compositor;
        const connector = context.output?.connector ?? null;
        const own = new Derive(() =>
            compositor.workspaces
                .get()
                .filter((/** @type {Workspace} */ ws) => on_output(ws.output.get(), connector)),
        );
        const shown = output === 'all' ? compositor.workspaces : own;
        const windows = windows_by_workspace(compositor, source !== undefined || caps.windows);
        const slot = (/** @type {Workspace} */ ws) => workspace_button(ws, format, apps, windows);
        const on_scroll = (/** @type {string} */ dir) => step(own.peek(), dir);
        return { child: row([each(shown, slot)]), props: scroll ? { on_scroll } : {} };
    },
});

/**
 * Each workspace's windows by its id, or null while that isn't known: without windows, or while
 * there are windows and none has a workspace (the generic backend). A window without one among
 * others that have one (one Niri hasn't placed yet) is left out.
 *
 * @param {Record<string, any>} compositor
 * @param {boolean} has_windows
 * @returns {Derive}
 */
export function windows_by_workspace(compositor, has_windows) {
    return new Derive(() => {
        if (!has_windows || !compositor.windows) return null;
        /** @type {Map<string, Window[]>} */
        const by_id = new Map();
        const list = /** @type {Window[]} */ (compositor.windows.get());
        for (const win of list) {
            const id = win.workspace.get();
            if (id !== null) by_id.set(id, [...(by_id.get(id) ?? []), win]);
        }
        return list.length > 0 && by_id.size === 0 ? null : by_id;
    });
}

/**
 * One workspace's button.
 *
 * @param {Workspace} ws
 * @param {((ws: Record<string, any>) => unknown) | undefined} format
 * @param {boolean} apps whether its windows' app icons follow the label
 * @param {Derive} windows by workspace id, or null
 */
function workspace_button(ws, format, apps, windows) {
    const text = format ? () => format(plain(ws)) : () => ws.name.get() ?? String(ws.index.get());
    const mine = new Derive(() => windows.get()?.get(ws.id) ?? []);
    const icon = (/** @type {Window} */ win) => app_icon(() => win.app_id.get());
    return button([label(text), ...(apps ? [each(mine, icon)] : [])], {
        class: {
            active: ws.active,
            focused: ws.focused,
            urgent: ws.urgent,
            empty: () => windows.get() !== null && mine.get().length === 0,
        },
        on_click: () => ws.focus(),
    });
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
    const next = list[active + scroll_sign(dir, true)];
    next?.focus();
}
