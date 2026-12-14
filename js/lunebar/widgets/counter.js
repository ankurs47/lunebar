// `w.counter` (widgets.md, "Behaviour widgets"): an icon and a count, such as unread
// notifications. The count hides at 0 and the widget has `.unread` while it's above;
// `hide_zero` hides the whole widget at 0.
import { any, boolean } from '../checks.js';
import { as_signal } from '../signal.js';
import { show } from './branch.js';
import { define_widget } from './define.js';
import { icon_check, icon as icon_widget } from './icon.js';
import { label } from './label.js';
import { module_widget } from './parts/module.js';

/** `w.counter(icon, count, { hide_zero })`. */
export const counter = define_widget('counter', {
    content: [icon_check, any],
    options: { hide_zero: boolean },
    fixed: ['hide_zero'],
    render([icon, count], { hide_zero = false }) {
        const n = as_signal(count);
        const unread = () => (Number(n.get()) || 0) > 0;
        return module_widget([icon_widget(icon), show(unread, label(n, { class: 'count' }))], {
            class: { unread },
            ...(hide_zero ? { visible: unread } : {}),
        });
    },
});
