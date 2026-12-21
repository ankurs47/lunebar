// Reading a `Forecast` for the forecast dropdown (`bar.dropdowns.weather`): the place, now, its
// details, the next six hours and three days.
import { derive, format, icon, w } from '../../lunebar/api.js';
import { TIME_FORMAT } from '../calendar.js';
import {
    condition,
    condition_classes,
    condition_tone,
    HOUR_MS,
    QUARTER_MS,
    WET_MM,
} from './data.js';

/**
 * @template T @typedef {import('../../lunebar/reactive/signal.js').Signal<T>} Signal
 */
/** @typedef {import('../../lunebar/icons/icon.js').IconRef} IconRef */
/** @typedef {import('./data.js').Forecast} Forecast */
/** @typedef {import('./data.js').Weather} Weather */
/** @typedef {import('./data.js').Hour} Hour */
/** @typedef {import('./data.js').Day} Day */

/**
 * Six hourly slots from the one `now` is in, across midnight.
 *
 * @param {Forecast} f
 * @param {number} now ms since the epoch
 */
export function next_hours(f, now) {
    return f.hours.filter((h) => h.at + HOUR_MS > now).slice(0, 6);
}

/**
 * The next sunrise by night and the next sunset by day, or `null` past the forecast.
 *
 * @param {Forecast} f
 * @param {boolean} night
 * @param {number} now
 * @returns {{ name: 'Sunrise' | 'Sunset', at: number } | null}
 */
export function next_sun(f, night, now) {
    const field = night ? 'sunrise' : 'sunset';
    const day = f.days.find((d) => d[field] > now);
    return day ? { name: night ? 'Sunrise' : 'Sunset', at: day[field] } : null;
}

/**
 * The highest UV index of today's daylight, or tomorrow's once today's sun has set.
 *
 * @param {Forecast} f
 * @param {number} now
 */
export function uv_max(f, now) {
    return f.days.find((d) => d.sunset > now)?.uv ?? null;
}

/**
 * When precipitation starts or stops within the next six hours, from 15-minute amounts:
 * `Rain from 17:15`, `Snow until 19:45`, `Dry for the next 6 h`; `null` without them.
 *
 * @param {Forecast} f
 * @param {number} now
 */
export function rain_outlook(f, now) {
    const quarters = f.quarters.filter((q) => q.at + QUARTER_MS > now);
    const first = quarters[0];
    const last = quarters.at(-1);
    if (!first || !last) return null;
    const wet = first.mm >= WET_MM;
    const change = quarters.find((q) => q.mm >= WET_MM !== wet);
    const what = precipitation_word(f, wet ? first.at : (change ?? first).at);
    if (!change) {
        const left = last.at + QUARTER_MS - now;
        const mins = Math.max(1, Math.round(left / 60_000));
        const span = mins < 60 ? `${mins} min` : `${Math.round(left / HOUR_MS)} h`;
        return `${wet ? what : 'Dry'} for the next ${span}`;
    }
    const time = clock_time(change.at, f.timezone);
    return wet ? `${what} until ${time}` : `${what} from ${time}`;
}

/**
 * `Snow` when the hour at `at` snows, else `Rain`.
 *
 * @param {Forecast} f
 * @param {number} at
 */
function precipitation_word(f, at) {
    const hour = f.hours.find((h) => h.at <= at && at < h.at + HOUR_MS);
    return hour && condition(hour.code, false).kind === 'snow' ? 'Snow' : 'Rain';
}

/**
 * A time of day in the place's time zone, as the calendar shows it: `17:15`.
 *
 * @param {number} at
 * @param {string} timezone
 */
function clock_time(at, timezone) {
    return format.time(at, TIME_FORMAT, { timezone });
}

// The dropdown

/**
 * The forecast's dropdown content: a panel of the condition's icon, the place, when it was updated
 * and a refresh button over the error line (from `status`), then now, details, the next hours, and
 * three days.
 *
 * @param {Weather} wx
 */
export function forecast_view(wx) {
    const data = wx.forecast;
    const f = () => /** @type {Forecast} */ (data.get());
    const ready = () => !data.pending.get();
    const updated = () => {
        if (data.updated.pending.get()) return '';
        const ago = format.ago(/** @type {number} */ (data.updated.get()), wx.clock.get());
        return `Updated ${ago}${origin_note(f())}`;
    };
    return w.panel({
        class: 'forecast',
        title: () => (ready() ? f().place : 'Weather'),
        subtitle: updated,
        icon: () => (ready() ? condition(f().now.code, wx.night.get()).icon : null),
        actions: [refresh_button(data)],
        status: data,
        width: 'lg',
        body: w.show(ready, () => [
            now_tile(wx, f),
            details(wx, f),
            hours_tile(wx, f),
            days_tile(f),
            w.note('Weather data by Open-Meteo.com', { xalign: 0 }),
        ]),
    });
}

/**
 * A refresh button, shown only while the last update failed: otherwise the next poll is soon
 * enough.
 *
 * @param {Weather['forecast']} data
 */
function refresh_button(data) {
    return w.icon_button(icon.refresh, {
        class: 'refresh',
        tooltip: 'Try again',
        visible: () => data.error.get() !== null,
        on_click: data.refresh,
    });
}

/**
 * ` · from your time zone` when the place is the time zone's city, a coarse guess; else nothing.
 *
 * @param {Forecast} f
 */
export function origin_note(f) {
    return f.origin === 'time_zone' ? ' · from your time zone' : '';
}

/**
 * A large icon and temperature beside the description, "Feels like" and the rain outlook, in a
 * section without a caption. Today's high and low are in the days below.
 *
 * @param {Weather} wx
 * @param {() => Forecast} f
 */
function now_tile(wx, f) {
    const code = () => ({ code: f().now.code, night: wx.night.get() });
    const outlook = derive(() => rain_outlook(f(), wx.clock.get()));
    return w.section(null, [
        w.row(
            [
                w.icon(() => condition(code().code, code().night).icon, {
                    size: 'lg',
                    tone: () =>
                        condition_tone(condition(code().code, code().night).kind, code().night),
                }),
                w.display(() => `${f().now.temp}°`),
                now_text(f, outlook),
            ],
            { gap: 'lg' },
        ),
    ]);
}

/**
 * The condition, what it feels like and the rain outlook, one over the other.
 *
 * @param {() => Forecast} f
 * @param {{ get: () => string | null }} outlook
 */
function now_text(f, outlook) {
    const dry = () => (outlook.get() ?? '').startsWith('Dry');
    return w.column(
        [
            w.title(() => condition(f().now.code, false).text, { xalign: 0 }),
            w.detail(() => `Feels like ${f().now.feels_like}°`, { xalign: 0 }),
            w.label(() => outlook.get() ?? '', {
                xalign: 0,
                tone: () => (dry() ? null : 'info'),
                emphasis: () => (dry() ? 'dim' : 'strong'),
                visible: () => outlook.get() !== null,
            }),
        ],
        { gap: 'xs', valign: 'center' },
    );
}

/**
 * Humidity, wind, UV index, and the next sunrise or sunset, in a row of panel tiles.
 *
 * @param {Weather} wx
 * @param {() => Forecast} f
 */
function details(wx, f) {
    const sun = () => next_sun(f(), wx.night.get(), wx.clock.get());
    const sun_time = () => {
        const s = sun();
        return s ? clock_time(s.at, f().timezone) : '—';
    };
    return w.row(
        [
            detail(icon.humidity, 'Humidity', () => `${f().now.humidity}%`, 'info'),
            detail(
                icon.wind,
                // Short: the four tiles share the widest one's width. The icon says "wind".
                () => `Gusts ${f().now.gusts} ${f().speed_unit}`,
                () => f().now.wind,
                null,
            ),
            detail(icon.uv, 'UV max', () => `${uv_max(f(), wx.clock.get()) ?? '—'}`, 'warning'),
            detail(
                () => (wx.night.get() ? icon.sunrise : icon.sunset),
                () => sun()?.name ?? 'Sunset',
                sun_time,
                'warning',
            ),
        ],
        { gap: 'md', homogeneous: true },
    );
}

/**
 * A tile of a detail: its icon (tinted by its meaning), the value, and the caption, centered
 * alike. The panel surface, small type for the padding.
 *
 * @param {IconRef | (() => IconRef)} image
 * @param {string | (() => string)} caption
 * @param {() => string} value
 * @param {'info' | 'warning' | null} tone
 */
function detail(image, caption, value, tone) {
    return w.column([w.icon(image, { size: 'md', tone }), w.title(value), w.caption(caption)], {
        surface: 'panel',
        size: 'sm',
        gap: 'xs',
    });
}

/**
 * Six hourly tiles from the current hour.
 *
 * @param {Weather} wx
 * @param {() => Forecast} f
 */
function hours_tile(wx, f) {
    const hours = derive(() => next_hours(f(), wx.clock.get()));
    const timezone = () => f().timezone;
    return w.section('Next hours', [
        w.row([w.each(hours, (/** @type {any} */ h) => hour_tile(h, timezone), { key: 'at' })], {
            gap: 'md',
            homogeneous: true,
        }),
    ]);
}

/**
 * The hour (`15:00`), its icon by its own day or night, temperature, and chance of rain,
 * `.likely` from 10%.
 *
 * @param {{ [K in keyof Hour]: Signal<Hour[K]> }} h
 * @param {() => string} timezone
 */
function hour_tile(h, timezone) {
    const hour_label = () => clock_time(h.at.get(), timezone());
    const which = () => ({ code: h.code.get(), night: h.night.get() });
    return w.column(
        [
            w.label(hour_label, { emphasis: 'muted' }),
            w.icon(() => condition(h.code.get(), h.night.get()).icon, {
                class: condition_classes(which),
                size: 'md',
                tone: () =>
                    condition_tone(condition(h.code.get(), h.night.get()).kind, h.night.get()),
            }),
            w.title(() => `${h.temp.get()}°`),
            chance(() => h.rain.get(), 10, { halign: 'center' }),
        ],
        { surface: 'sunken', size: 'sm', gap: 'xs' },
    );
}

/**
 * Three days in a grid: name, icon, the condition and its total, low, high, and the day's
 * highest chance of rain.
 *
 * @param {() => Forecast} f
 */
function days_tile(f) {
    const rows = derive(() =>
        f().days.map((d, i) => ({ ...d, name: day_name(d, i, f().timezone) })),
    );
    return w.section('Forecast', [
        w.grid([w.each(rows, (/** @type {any} */ d) => day_row(d), { key: 'date' })], {
            columns: 6,
            gap: 'md',
        }),
    ]);
}

/**
 * `Today`, `Tomorrow`, then the weekday in the place's time zone.
 *
 * @param {Day} d
 * @param {number} i
 * @param {string} timezone
 */
export function day_name(d, i, timezone) {
    if (i === 0) return 'Today';
    if (i === 1) return 'Tomorrow';
    return format.time(d.date, '%A', { timezone });
}

/**
 * A day's cells: the name, its icon, the condition and its total, the low and high (cool and
 * warm), and the chance of rain.
 *
 * @param {{ [K in keyof Day | 'name']: Signal<any> }} d
 */
function day_row(d) {
    const which = () => ({ code: d.code.get(), night: false });
    return [
        w.title(d.name, { xalign: 0 }),
        w.icon(() => condition(d.code.get(), false).icon, {
            class: condition_classes(which),
            size: 'md',
            tone: () => condition_tone(condition(d.code.get(), false).kind, false),
        }),
        // A long summary wraps rather than widening the dropdown.
        w.detail(d.summary, { hexpand: true, xalign: 0, max_chars: 24, wrap: true }),
        w.label(() => `${d.low.get()}°`, { xalign: 1, tone: 'info' }),
        w.label(() => `${d.high.get()}°`, { xalign: 1, tone: 'warning' }),
        chance(() => d.rain.get(), 1, { halign: 'end' }),
    ];
}

/**
 * The chance of rain after a rain icon, info once it reaches `likely` percent.
 *
 * @param {() => number} percent
 * @param {number} likely
 * @param {{ halign: 'center' | 'end' }} options
 */
function chance(percent, likely, { halign }) {
    const on = () => percent() >= likely;
    return w.row(
        [
            w.icon(icon.umbrella, {
                size: 'sm',
                tone: () => (on() ? 'info' : null),
                emphasis: () => (on() ? null : 'muted'),
            }),
            w.label(() => `${percent()}%`, {
                tone: () => (on() ? 'info' : null),
                emphasis: () => (on() ? null : 'muted'),
            }),
        ],
        { class: { likely: on }, gap: 'xs', halign },
    );
}
