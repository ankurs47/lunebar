// `w.workspaces` (builtins.md): a button per workspace on the bar's output, labelled with its name,
// else its index; a click focuses it, scrolling steps through the output's workspaces. Each button
// keeps its identity by workspace id, so CSS transitions on `.active` run. App icons and `.empty`
// come with #38.
import { caps } from '../caps.js';
import { plain } from '../service.js';
import { Derive, Signal } from '../signal.js';
import { svc } from '../svc.js';
import { row } from '../widgets/box.js';
import { button } from '../widgets/button.js';
import { each } from '../widgets/each.js';
import { label } from '../widgets/label.js';
import { boolean, callback, fixed, one_of } from '../widgets/props.js';
import { builtin } from './builtin.js';

/** @typedef {import('../svc.js').Workspace} Workspace */

/** @type {import('../widgets/props.js').Check} */
const service = (v) =>
    /** @type {any} */ (v)?.workspaces instanceof Signal ? null : 'a service with workspaces';

/** `w.workspaces({ output, format, scroll, source })`. */
export const workspaces = builtin({
    type: 'workspaces',
    options: {
        output: fixed(one_of('own', 'all')),
        format: fixed(callback),
        scroll: fixed(boolean),
        source: fixed(service),
    },
    available: ({ source }) => source !== undefined || caps.workspaces,
    render({ output = 'own', format, scroll = true, source }, { output: bar_output }) {
        const compositor = source ?? svc.compositor;
        const connector = bar_output?.connector ?? null;
        // A workspace whose output is unknown shows on every bar.
        const own = new Derive(() =>
            compositor.workspaces.get().filter((/** @type {Workspace} */ ws) => {
                const on = ws.output.get();
                return on === null || connector === null || on === connector;
            }),
        );
        const shown = output === 'all' ? compositor.workspaces : own;
        const child = row([each(shown, (/** @type {Workspace} */ ws) => slot(ws, format))]);
        const on_scroll = (/** @type {string} */ dir) => step(own.peek(), dir);
        return { child, props: scroll ? { on_scroll } : {} };
    },
});

/**
 * One workspace's button.
 *
 * @param {Workspace} ws
 * @param {((ws: Record<string, any>) => unknown) | undefined} format
 */
function slot(ws, format) {
    const text = format ? () => format(plain(ws)) : () => ws.name.get() ?? String(ws.index.get());
    return button(label(text), {
        class: { active: ws.active, focused: ws.focused, urgent: ws.urgent },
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
    const next = list[active + (dir === 'down' || dir === 'right' ? 1 : -1)];
    next?.focus();
}
