// `w.urgent` (builtins.md): an alert and the app icons of the windows asking for attention that
// aren't focused, on any workspace or output; a click goes to the first. Hidden while there are none.
import { derive, icon, w } from '../../lunebar/api.js';
import { service_of, service_with } from '../source.js';
import { app_icon, title_of } from './windows.js';

/** @typedef {import('../../lunebar/services/svc.js').Window} Window */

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
        // A clickable row with its tone said, not a button styled by its class name.
        return w.row([w.icon(icon.alert), icons], {
            tone: 'danger',
            visible: () => windows.get().length > 0,
            tooltip: {
                title: () =>
                    windows
                        .get()
                        .map((w) => title_of(w))
                        .join(', '),
                detail: 'asking for attention',
                hints: { click: 'go there' },
            },
            on_click: () => windows.peek()[0]?.focus(),
        });
    },
});
