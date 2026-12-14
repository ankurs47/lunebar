// `w.urgent` (builtins.md): an alert and the app icons of the windows asking for attention that
// aren't focused, on any workspace or output; a click goes to the first. Hidden while there are none.
import { derive, icon, w } from '../index.js';
import { service_of, service_with } from './source.js';
import { app_icon, title_of } from './windows.js';

/** @typedef {import('../svc.js').Window} Window */

/** `w.urgent({ source })`. */
export const urgent = w.define('urgent', {
    options: { source: service_with('windows') },
    fixed: ['source'],
    render(_, { source }) {
        const service = service_of(source, 'compositor', ['windows', 'urgent']);
        if (!service) return null;
        const windows = derive(() =>
            /** @type {Window[]} */ (service.windows.get()).filter(
                (w) => w.urgent.get() && !w.focused.get(),
            ),
        );
        const icons = w.each(windows, (/** @type {Window} */ win) =>
            app_icon(() => win.app_id.get()),
        );
        const titles = () => windows.get().map((w) => title_of(w));
        return w.button(w.row([w.icon(icon.alert), icons], { spacing: 2 }), {
            visible: () => windows.get().length > 0,
            tooltip: () => `${titles().join(', ')} · click to go there`,
            on_click: () => windows.peek()[0]?.focus(),
        });
    },
});
