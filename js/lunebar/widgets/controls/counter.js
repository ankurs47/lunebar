// `w.counter` (widgets.md, "Behaviour widgets"): an icon and a count, such as unread
// notifications. The count hides at 0 and the widget has `.unread` while it's above;
// `hide_zero` hides the whole widget at 0.

import { as_signal } from '../../reactive/signal.js';
import { any, boolean } from '../../validate/checks.js';
import { row } from '../primitives/box.js';
import { show } from '../primitives/branch.js';
import { icon_check, icon as icon_widget } from '../primitives/icon.js';
import { label } from '../primitives/label.js';
import { define_widget } from '../runtime/define.js';

/** `w.counter(icon, count, { hide_zero })`. */
export const counter = define_widget('counter', {
    content: [icon_check, any],
    options: { hide_zero: boolean },
    fixed: ['hide_zero'],
    render([icon, count], { hide_zero = false }) {
        const n = as_signal(count);
        const unread = () => (Number(n.get()) || 0) > 0;
        return row([icon_widget(icon), show(unread, label(n, { class: 'count' }))], {
            class: { unread },
            ...(hide_zero ? { visible: unread } : {}),
        });
    },
});
