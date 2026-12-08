// `w.counter` (widgets.md, "Behaviour widgets"): an icon and a count, such as unread
// notifications. The count hides at 0 and the widget has `.unread` while it's above;
// `hide_zero` hides the whole widget at 0.
import { builtin } from '../builtins/builtin.js';
import { any, boolean } from '../checks.js';
import { as_signal } from '../signal.js';
import { row } from './box.js';
import { show } from './branch.js';
import { icon_check, icon as icon_widget } from './icon.js';
import { label } from './label.js';
import { fixed, value } from './props.js';

/** `w.counter(icon, count, { hide_zero })`. */
export const counter = builtin({
    type: 'counter',
    content: ['icon', 'count'],
    options: { icon: value(icon_check), count: value(any), hide_zero: fixed(boolean) },
    render({ icon, count, hide_zero = false }) {
        const n = as_signal(count);
        const unread = () => (Number(n.get()) || 0) > 0;
        return {
            child: row([icon_widget(icon), show(unread, label(n, { class: 'count' }))], {
                class: { unread },
            }),
            props: hide_zero ? { visible: unread } : {},
        };
    },
});
