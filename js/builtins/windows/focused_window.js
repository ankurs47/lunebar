// `w.focused_window` (builtins.md): the focused window's app icon and title, hidden while no window
// has focus; a middle click closes it.
import { check, derive, w } from '../../lunebar/api.js';
import { service_of, service_with } from '../source.js';
import { app_icon, on_output, title_of } from './windows.js';

/** @typedef {import('../../lunebar/services/svc.js').Window} Window */

/** `w.focused_window({ max_chars, icon, format, output, source })`. */
export const focused_window = w.define('focused_window', {
    options: {
        max_chars: check.number,
        icon: check.boolean,
        format: check.callback,
        output: check.one_of('any', 'own'),
        source: service_with('windows'),
    },
    fixed: ['max_chars', 'icon', 'format', 'output', 'source'],
    render(_, { max_chars = 50, icon = true, format, output = 'any', source }, context) {
        const service = service_of(source, 'compositor', ['windows']);
        if (!service) return null;
        const connector = output === 'own' ? (context.output?.connector ?? null) : null;
        const focused = derive(() => {
            const win = /** @type {Window[]} */ (service.windows.get()).find((w) =>
                w.focused.get(),
            );
            return win && on_output(win.output.get(), connector) ? win : null;
        });
        /** @type {<T>(f: (win: Window) => T) => () => T | null} */
        const read = (f) => () => {
            const win = focused.get();
            return win ? f(win) : null;
        };
        const title = read((win) => (format ? format(win) : title_of(win)));
        const parts = [w.label(title, { max_chars, class: 'title' })];
        if (icon) parts.unshift(app_icon(() => focused.get()?.app_id.get() ?? null));
        return w.row(parts, {
            class: {
                floating: read((win) => win.floating.get()),
                fullscreen: read((win) => win.fullscreen.get()),
            },
            visible: () => focused.get() !== null,
            tooltip: { title: read(title_of), hints: { middle_click: 'close it' } },
            on_middle_click: () => focused.peek()?.close(),
        });
    },
});
