// `w.calendar`: a month grid with day selection, as a GtkCalendar (widgets.md). Dates are
// `'YYYY-MM-DD'` strings, or Dates on the way in; `marked` days show in whichever month is shown.

import { boolean, callback } from '../checks.js';
import { call } from '../task.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { fixed, value } from './props.js';
import { Widget } from './widget.js';

const DATE = /^(\d{4})-(\d{2})-(\d{2})$/;

/** @type {import('./props.js').Check} */
const date_check = (v) =>
    v == null || (v instanceof Date && !Number.isNaN(v.getTime())) || is_day(v)
        ? null
        : "a date like '2026-12-05', or a Date";

/**
 * Whether `v` is `'YYYY-MM-DD'` naming a day that exists (not `'2026-02-30'`).
 *
 * @param {unknown} v
 */
export function is_day(v) {
    const match = typeof v === 'string' ? DATE.exec(v) : null;
    if (!match) return false;
    const [year, month, day] = match.slice(1).map(Number);
    const date = new Date(year, month - 1, day);
    return date.getMonth() === month - 1 && date.getDate() === day;
}

/** @type {import('./props.js').Check} */
const dates_check = (v) =>
    Array.isArray(v) && v.every((d) => d != null && date_check(d) === null)
        ? null
        : "a list of dates like '2026-12-05'";

/** `w.calendar(date, { week_numbers, marked, on_select })`; `on_select('2026-12-05')`. */
export const calendar = define({
    type: 'calendar',
    content: ['date'],
    props: {
        ...COMMON_PROPS,
        date: value(date_check),
        week_numbers: value(boolean),
        marked: value(dates_check),
        on_select: fixed(callback),
    },
    build(bp, mount) {
        const widget = new Widget('calendar');
        // Setting the date emits the same signal as a click; this tells them apart.
        let applying = false;
        bind_prop(bp, 'date', mount, (v) => {
            if (v == null) return;
            applying = true;
            try {
                widget.invoke('set_date', date_text(v));
            } finally {
                applying = false;
            }
        });
        bind_prop(bp, 'week_numbers', mount, (v) => widget.set('show_week_numbers', v));
        bind_marks(widget, bp, mount);
        const on_select = bp.props.on_select;
        if (typeof on_select === 'function') {
            widget.on('select', (date) => {
                if (!applying) call(mount.owner, 'w.calendar on_select', on_select, date);
            });
        }
        apply_common(widget, bp, mount);
        return widget;
    },
});

/**
 * Marks the `marked` days that fall in the shown month, again as the month changes.
 *
 * @param {Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
function bind_marks(widget, bp, mount) {
    if (!('marked' in bp.props)) return;
    /** @type {(string | Date)[]} */
    let marked = [];
    const mark = () => {
        widget.invoke('clear_marks');
        // GTK's month counts from 0.
        const shown = `${widget.get('year')}-${String(widget.get('month') + 1).padStart(2, '0')}-`;
        for (const d of marked.map(date_text)) {
            if (d.startsWith(shown)) widget.invoke('mark_day', Number(d.slice(8)));
        }
    };
    bind_prop(bp, 'marked', mount, (v) => {
        marked = v;
        mark();
    });
    widget.on('notify::month', mark);
    widget.on('notify::year', mark);
}

/**
 * @param {string | Date} d
 * @returns {string} `'YYYY-MM-DD'`, a Date's in local time
 */
export function date_text(d) {
    if (typeof d === 'string') return d;
    const pad = (/** @type {number} */ n) => String(n).padStart(2, '0');
    return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}`;
}
