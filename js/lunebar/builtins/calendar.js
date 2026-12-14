// The calendar (builtins.md, `w.clock`'s dropdown; `bar.dropdowns.calendar`): today's date, ISO
// week and time over a month view. The month is a `w.grid` of `w.each` cells keyed by position, so
// moving between months only changes their text and classes. Dates are day numbers (days since
// 1970-01-01), so no time zone or DST shift moves a day; names come from GLib, as QuickJS has no
// `Intl`. Built per open, so it ticks only while it shows.
import { check, exec, format, icon, poll, state, w } from '../index.js';

/** A plain object, of any values: `null` when it is one. */
const is_object = check.record_of(check.any);

/**
 * @typedef {object} CalendarOptions
 * @property {boolean} [week_numbers] a column of ISO week numbers; `true`
 * @property {boolean} [seconds] the time to the second; `true`
 * @property {number} [first_weekday] 1 Monday ... 7 Sunday; the locale's
 * @property {string} [timezone] an IANA name; local time
 *
 * @typedef {'corner' | 'weekday' | 'week' | 'day'} CellKind
 *
 * @typedef {object} Cell one of the grid's cells
 * @property {number} slot its position, the key
 * @property {CellKind} kind
 * @property {string} text
 * @property {boolean} today
 * @property {boolean} other a day of the month before or after
 * @property {boolean} weekend
 */

const DAY_MS = 86_400_000;
const WEEKS = 6;

/** @param {unknown} v */
export function weekday_check(v) {
    return Number.isInteger(v) && Number(v) >= 1 && Number(v) <= 7
        ? null
        : 'a weekday, 1 (Monday) to 7 (Sunday)';
}

/**
 * The clock's `calendar` option: `false`, or the calendar's options but `timezone`.
 *
 * @param {unknown} v
 */
export function calendar_option(v) {
    const expected = '{ week_numbers, seconds, first_weekday }, or false';
    if (v === false) return null;
    if (is_object(v) !== null) return expected;
    const { week_numbers, seconds, first_weekday, ...rest } = /** @type {CalendarOptions} */ (v);
    const flag = (/** @type {unknown} */ f) => f === undefined || typeof f === 'boolean';
    const weekday = first_weekday === undefined || weekday_check(first_weekday) === null;
    const fine = flag(week_numbers) && flag(seconds) && weekday && !Object.keys(rest).length;
    return fine ? null : expected;
}

/**
 * The calendar's content.
 *
 * @param {CalendarOptions} [options]
 */
export function calendar(options = {}) {
    const { week_numbers = true, seconds = true, first_weekday, timezone } = options;
    const now = poll(seconds ? 1 : 60, () => Date.now(), { align: true, init: Date.now() });
    const at = (/** @type {string} */ f) => () => format.time(now.get(), f, { timezone });
    const today = () => day_of(format.time(now.get(), '%Y-%m-%d', { timezone }));
    const current = () => month_of(today());
    const shown = state(current());
    const weekday = first_weekday === undefined ? locale_weekday() : () => first_weekday;
    const cells = () => month_cells(shown.get(), today(), weekday(), week_numbers);
    return w.column(
        [
            w.header(at('%A'), {
                icon: icon.calendar,
                subtitle: at('%-d %B %Y'),
                // The ISO week is a quiet detail, not a badge: plain dim text at the end.
                trailing: w.detail(at('Week %V'), { valign: 'center' }),
            }),
            w.section('Now', [time_row(at, seconds)]),
            w.section(null, [month_bar(shown, current), month_grid(shown, cells, week_numbers)]),
        ],
        { class: 'calendar', spacing: 8, min_width: 300 },
    );
}

/**
 * The time large, its seconds smaller beside it, and the day of the year.
 *
 * @param {(format: string) => () => string} at
 * @param {boolean} seconds
 */
function time_row(at, seconds) {
    return w.row(
        [
            w.display(at('%H:%M')),
            seconds && w.display(at(':%S'), { size: 'sm', emphasis: 'muted', valign: 'end' }),
            w.detail(at('Day %-j'), { hexpand: true, xalign: 1, valign: 'end' }),
        ],
        { spacing: 2 },
    );
}

/**
 * The shown month's name between its arrows, and "Today" while another month shows. The buttons
 * are plain controls: the one control hover, "Today" tinted in the accent.
 *
 * @param {import('../signal.js').State<number>} shown
 * @param {() => number} current today's month
 */
function month_bar(shown, current) {
    const step = (/** @type {number} */ by) => () => shown.update((m) => m + by);
    return w.row(
        [
            w.button(w.icon(icon.chevron_left), {
                class: 'previous',
                tooltip: 'Previous month',
                on_click: step(-1),
            }),
            w.title(() => format.time(date_text(first_day(shown.get())), '%B %Y'), {
                class: 'month',
                hexpand: true,
            }),
            w.button('Today', {
                class: 'go_today',
                tone: 'accent',
                variant: 'plain',
                visible: () => shown.get() !== current(),
                on_click: () => shown.set(current()),
            }),
            w.button(w.icon(icon.chevron_right), {
                class: 'next',
                tooltip: 'Next month',
                on_click: step(1),
            }),
        ],
        { class: 'month_bar', spacing: 4 },
    );
}

/** The cells' size: day columns a two-digit day wide, the week column narrower, the rows one
    line tall. @param {CellKind} kind */
function cell_size(kind) {
    return {
        min_width: kind === 'week' ? 20 : kind === 'day' ? 26 : 0,
        min_height: 23,
    };
}

/**
 * The weekday names and six weeks of days; scrolling changes month. The one-off grid: its cells
 * are plain controls filling their cell, sized by `cell_size`; today is the one `selected` state
 * with the accent filled, and the loudness of the rest comes from `emphasis`.
 *
 * @param {import('../signal.js').State<number>} shown
 * @param {() => Cell[]} cells
 * @param {boolean} week_numbers
 */
function month_grid(shown, cells, week_numbers) {
    /** @param {Record<keyof Cell, import('../signal.js').Signal>} c */
    const cell = (c) => {
        // A cell's kind never changes: its slot decides it. Its state stays a class for overrides.
        const kind = c.kind.get();
        return w.button(c.text, {
            class: [kind, { selected: c.today, today: c.today }],
            tone: () => (c.today.get() ? 'accent' : null),
            variant: () => (c.today.get() ? 'filled' : null),
            emphasis: () => emphasis_of(c),
            hexpand: true,
            ...cell_size(kind),
        });
    };
    /** @param {string} dir */
    const on_scroll = (dir) => {
        if (dir === 'up' || dir === 'down') shown.update((m) => m + (dir === 'up' ? -1 : 1));
    };
    return w.grid([w.each(cells, cell, { key: 'slot' })], {
        columns: week_numbers ? 8 : 7,
        spacing: 2,
        on_scroll,
    });
}

/**
 * A cell's loudness: today strong, other months' days and the week numbers faint, weekends and
 * the weekday heading dim.
 *
 * @param {Record<keyof Cell, import('../signal.js').Signal>} c
 */
function emphasis_of(c) {
    if (c.today.get()) return 'strong';
    const kind = c.kind.get();
    if (kind === 'week' || c.other.get()) return 'faint';
    return c.weekend.get() || kind === 'weekday' ? 'dim' : null;
}

/**
 * The grid's cells for `month` (`year * 12 + month - 1`): a heading row, then up to six weeks
 * from `first_weekday` (1 Monday ... 7 Sunday), each led by its ISO week number with
 * `week_numbers`. A trailing week that holds no day of the month is dropped, so the grid ends on
 * the month's last row.
 *
 * @param {number} month
 * @param {number} today a day number
 * @param {number} first_weekday
 * @param {boolean} week_numbers
 * @returns {Cell[]}
 */
export function month_cells(month, today, first_weekday, week_numbers) {
    const first = first_day(month);
    const start = first - ((weekday_of(first) - first_weekday + 7) % 7);
    /** @type {Omit<Cell, 'slot'>[]} */
    const cells = [];
    const plain = { today: false, other: false, weekend: false };
    if (week_numbers) cells.push({ kind: 'corner', text: '', ...plain });
    for (let i = 0; i < 7; i++) {
        // Two letters, as a month view shows them: 'Mo', 'Tu'.
        const text = [...format.time(date_text(start + i), '%a')].slice(0, 2).join('');
        cells.push({ kind: 'weekday', text, ...plain, weekend: weekday_of(start + i) > 5 });
    }
    for (let row = start; row < start + WEEKS * 7; row += 7) {
        if (week_numbers) cells.push({ kind: 'week', text: String(iso_week(row)), ...plain });
        for (let day = row; day < row + 7; day++) cells.push(day_cell(day, month, today));
    }
    trim_other_weeks(cells, week_numbers);
    return cells.map((c, slot) => ({ slot, ...c }));
}

/**
 * Drops trailing rows made only of other months' days, keeping the heading and at least one week.
 *
 * @param {Omit<Cell, 'slot'>[]} cells
 * @param {boolean} week_numbers
 */
function trim_other_weeks(cells, week_numbers) {
    const width = week_numbers ? 8 : 7;
    while (cells.length > 2 * width) {
        const last = cells.slice(-width);
        const days = week_numbers ? last.slice(1) : last;
        if (!days.every((c) => c.other)) break;
        cells.splice(-width);
    }
}

/**
 * @param {number} day
 * @param {number} month
 * @param {number} today
 * @returns {Omit<Cell, 'slot'>}
 */
function day_cell(day, month, today) {
    const date = civil(day);
    return {
        kind: 'day',
        text: String(date.day),
        today: day === today,
        other: month_of(day) !== month,
        weekend: weekday_of(day) > 5,
    };
}

/**
 * The ISO week of the row starting on `start`: that of its Thursday.
 *
 * @param {number} start a day number
 */
export function iso_week(start) {
    const thursday = start + ((4 - weekday_of(start) + 7) % 7);
    const { year } = civil(thursday);
    return Math.floor((thursday - day_number(year, 1, 1)) / 7) + 1;
}

/**
 * The locale's first weekday, from glibc's `locale`, asked once: Monday until it answers, and if
 * it fails (another libc).
 *
 * @returns {() => number}
 */
function locale_weekday() {
    if (!asked) {
        asked = true;
        exec(['locale', 'week-1stday', 'first_weekday'], { timeout: 5 }).then(
            (r) => {
                const day = first_weekday_of(r.stdout);
                if (day !== null) from_locale.set(day);
            },
            (e) => console.warn(`calendar: the locale's first weekday is unknown (${e}); Monday`),
        );
    }
    return () => from_locale.get();
}

const from_locale = state(1);
let asked = false;

/**
 * The first weekday (1 Monday ... 7 Sunday) in `locale week-1stday first_weekday`'s output: a
 * day that starts a week (`19971130`, a Sunday), and the first weekday counted from it (1 is
 * that day). `null` when it isn't that.
 *
 * @param {string} stdout
 */
export function first_weekday_of(stdout) {
    const [stamp, nth] = stdout.trim().split('\n');
    const match = /^(\d{4})(\d{2})(\d{2})$/.exec(stamp ?? '');
    const n = Number(nth);
    if (!match || !Number.isInteger(n) || n < 1 || n > 7) return null;
    const base = day_number(Number(match[1]), Number(match[2]), Number(match[3]));
    return ((weekday_of(base) - 1 + n - 1) % 7) + 1;
}

/** @param {number} year @param {number} month 1-12 @param {number} day */
function day_number(year, month, day) {
    return Date.UTC(year, month - 1, day) / DAY_MS;
}

/** @param {number} day a day number */
function civil(day) {
    const date = new Date(day * DAY_MS);
    return { year: date.getUTCFullYear(), month: date.getUTCMonth() + 1, day: date.getUTCDate() };
}

/**
 * 1 Monday ... 7 Sunday.
 *
 * @param {number} day a day number
 */
function weekday_of(day) {
    return ((new Date(day * DAY_MS).getUTCDay() + 6) % 7) + 1;
}

/** @param {number} day a day number */
function month_of(day) {
    const { year, month } = civil(day);
    return year * 12 + month - 1;
}

/** @param {number} month `year * 12 + month - 1` */
function first_day(month) {
    return day_number(Math.floor(month / 12), (month % 12) + 1, 1);
}

/**
 * `'YYYY-MM-DD'` as a day number.
 *
 * @param {string} text
 */
export function day_of(text) {
    const [year, month, day] = text.split('-').map(Number);
    return day_number(year, month, day);
}

/**
 * A day number as `'YYYY-MM-DD'`.
 *
 * @param {number} day
 */
export function date_text(day) {
    return new Date(day * DAY_MS).toISOString().slice(0, 10);
}
