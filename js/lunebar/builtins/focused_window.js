// `w.focused_window` (builtins.md): the focused window's app icon and title, hidden while no window
// has focus; a middle click closes it.
import { caps } from '../caps.js';
import { boolean, callback, number, one_of } from '../checks.js';
import { plain } from '../service.js';
import { Derive } from '../signal.js';
import { svc } from '../svc.js';
import { row } from '../widgets/box.js';
import { label } from '../widgets/label.js';
import { fixed } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { app_icon, escape_markup, on_output, service_with, title_of } from './windows.js';

/** @typedef {import('../svc.js').Window} Window */

/** `w.focused_window({ max_chars, icon, format, output, source })`. */
export const focused_window = builtin({
    type: 'focused_window',
    options: {
        max_chars: fixed(number),
        icon: fixed(boolean),
        format: fixed(callback),
        output: fixed(one_of('any', 'own')),
        source: fixed(service_with('windows')),
    },
    available: ({ source }) => source !== undefined || caps.windows,
    render({ max_chars = 50, icon = true, format, output = 'any', source }, context) {
        const connector = output === 'own' ? (context.output?.connector ?? null) : null;
        const focused = new Derive(() => {
            const all = /** @type {Window[]} */ ((source ?? svc.compositor).windows.get());
            const win = all.find((w) => w.focused.get());
            return win && on_output(win.output.get(), connector) ? win : null;
        });
        const read = (/** @type {(win: Window) => unknown} */ f) => () => {
            const win = focused.get();
            return win ? f(win) : null;
        };
        const title = read((win) => (format ? format(plain(win)) : title_of(win)));
        const parts = [label(title, { max_chars, class: 'title' })];
        if (icon) parts.unshift(app_icon(() => focused.get()?.app_id.get() ?? null));
        // On the row itself, so a `class` given adds to them rather than replacing them.
        const states = {
            floating: read((win) => win.floating.get()),
            fullscreen: read((win) => win.fullscreen.get()),
        };
        const tooltip = read((win) => `${escape_markup(title_of(win))} · middle-click to close it`);
        return {
            child: row(parts, { class: states }),
            props: {
                visible: () => focused.get() !== null,
                tooltip,
                on_middle_click: () => focused.peek()?.close(),
            },
        };
    },
});
