// `w.urgent` (builtins.md): an alert and the app icons of the windows asking for attention that
// aren't focused, on any workspace or output; a click goes to the first. Hidden while there are none.
import { caps } from '../caps.js';
import { icon } from '../icons/icon.js';
import { Derive } from '../signal.js';
import { svc } from '../svc.js';
import { button } from '../widgets/button.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { fixed } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { app_icon, escape_markup, service_with, title_of } from './windows.js';

/** @typedef {import('../svc.js').Window} Window */

/** `w.urgent({ source })`. */
export const urgent = builtin({
    type: 'urgent',
    options: { source: fixed(service_with('windows')) },
    available: ({ source }) => source !== undefined || (caps.windows && caps.urgent),
    render({ source }) {
        const windows = new Derive(() =>
            /** @type {Window[]} */ ((source ?? svc.compositor).windows.get()).filter(
                (w) => w.urgent.get() && !w.focused.get(),
            ),
        );
        const icons = each(windows, (/** @type {Window} */ win) =>
            app_icon(() => win.app_id.get()),
        );
        const titles = () =>
            windows.get().map((/** @type {Window} */ w) => escape_markup(title_of(w)));
        return {
            // The class on the button itself, so a `class` given adds to it.
            child: button([icon_widget(icon.alert), icons], { class: 'urgent' }),
            props: {
                visible: () => windows.get().length > 0,
                tooltip: () => `${titles().join(', ')} · click to go there`,
                on_click: () => windows.peek()[0]?.focus(),
            },
        };
    },
});
