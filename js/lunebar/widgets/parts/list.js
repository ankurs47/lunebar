// `w.list` (widgets.md, "Parts"): `w.each`'s rows under the status lines of the work that fills
// them, with a placeholder once there is a value and no rows.

import { as_signal } from '../../reactive/signal.js';
import { STATUS } from '../../reactive/status_protocol.js';
import { callback, one_of, text } from '../../validate/checks.js';
import { column } from '../primitives/box.js';
import { each, key_check, list as list_check } from '../primitives/each.js';
import { GAPS } from '../primitives/gap.js';
import { icon_check } from '../primitives/icon.js';
import { define_widget } from '../runtime/define.js';
import { check_status } from '../runtime/status.js';
import { status_line } from '../runtime/status_line.js';
import { empty as empty_widget } from './empty.js';
import { current, text_of } from './text.js';

/** `w.list(items, row, { key, empty, empty_icon, status, gap })`. */
export const list = define_widget('list', {
    content: [list_check, callback],
    options: {
        key: key_check,
        empty: text,
        empty_icon: icon_check,
        status: check_status,
        gap: one_of(...GAPS),
    },
    fixed: [1, 'key', 'status', 'gap'],
    render([items, row], { key, empty, empty_icon, status, gap }) {
        const rows = as_signal(items);
        const phase = status === undefined ? null : status[STATUS]().phase;
        // A value: not pending, nor failed without one.
        const settled = () => phase === null || phase.get() === null || phase.get() === 'stale';
        const none = () => !rows.pending.get() && rows.get().length === 0 && settled();
        const placeholder = text_of(empty);
        const shown = () =>
            none() &&
            (typeof placeholder.shown === 'function' ? placeholder.shown() : placeholder.shown);
        return column(
            [
                status !== undefined && status_line(status),
                empty !== undefined &&
                    empty_widget(empty_icon, () => (shown() ? current(placeholder.text) : null), {
                        visible: shown,
                    }),
                each(items, row, { key }),
            ],
            { gap },
        );
    },
});
