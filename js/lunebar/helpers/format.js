// `bar.format` (api.md, "Reactivity"): the text built-ins show for common values, so a custom
// widget reads the same as a built-in. Each is a plain function of a number; `null` (a value that
// doesn't apply) is `''`.

import { host } from '../core/host.js';
import { argument, check_options } from '../validate/arguments.js';
import { number, one_of, optional_number, string } from '../validate/checks.js';
import { scaled } from './units.js';

const UNKNOWN = '';
const BYTE_UNITS = ['B', 'KiB', 'MiB', 'GiB', 'TiB', 'PiB'];
const RATE_UNITS = ['B/s', 'KB/s', 'MB/s', 'GB/s'];

/**
 * `level` as `'40%'`.
 *
 * @param {number | null} level
 */
export function percent(level) {
    return known('bar.format.percent', level) ? `${Math.round(level)}%` : UNKNOWN;
}

/**
 * `seconds` as `'2 h 10 min'`, `'40 min'` or `'1 h'`, at least a minute; with `style: 'clock'`,
 * as `'3:45'` or `'1:02:03'`.
 *
 * @param {number | null} seconds
 * @param {{ style?: 'words' | 'clock' }} [opts]
 */
export function duration(seconds, opts = {}) {
    const { style = 'words' } = check_options('bar.format.duration', DURATION_OPTIONS, opts);
    if (!known('bar.format.duration', seconds)) return UNKNOWN;
    return style === 'clock' ? clock(seconds) : words(seconds);
}

const DURATION_OPTIONS = { style: one_of('words', 'clock') };

/** @param {number} seconds */
function words(seconds) {
    const minutes = Math.max(1, Math.round(seconds / 60));
    const [h, m] = [Math.floor(minutes / 60), minutes % 60];
    if (h === 0) return `${m} min`;
    return m === 0 ? `${h} h` : `${h} h ${m} min`;
}

/** @param {number} seconds */
function clock(seconds) {
    const total = Math.max(0, Math.round(seconds));
    const [h, m, s] = [Math.floor(total / 3600), Math.floor(total / 60) % 60, total % 60];
    const two = (/** @type {number} */ n) => String(n).padStart(2, '0');
    return h === 0 ? `${m}:${two(s)}` : `${h}:${two(m)}:${two(s)}`;
}

/**
 * `count` bytes in binary units: `'512 B'`, `'1.5 GiB'`, `'12 GiB'` (one decimal below 10).
 *
 * @param {number | null} count
 */
export function bytes(count) {
    if (!known('bar.format.bytes', count)) return UNKNOWN;
    return scaled(count, 1024, BYTE_UNITS, 10);
}

/**
 * `per_second` bytes a second in decimal units, as network tools show them: `'12 B/s'`,
 * `'340 KB/s'`, `'1.2 MB/s'` (one decimal below 100).
 *
 * @param {number | null} per_second
 */
export function rate(per_second) {
    if (!known('bar.format.rate', per_second)) return UNKNOWN;
    return scaled(per_second, 1000, RATE_UNITS, 100);
}

/**
 * `degrees` as `'45°C'`.
 *
 * @param {number | null} degrees
 */
export function celsius(degrees) {
    return known('bar.format.celsius', degrees) ? `${Math.round(degrees)}°C` : UNKNOWN;
}

/**
 * How long before `now` the time `ms` was: `'just now'` under a minute, then `'5 min ago'`,
 * `'3 h ago'`, `'2 d ago'`. Both are ms since the epoch.
 *
 * @param {number | null} ms
 * @param {number} [now]
 */
export function ago(ms, now = Date.now()) {
    argument('bar.format.ago', number, now, 'now');
    if (!known('bar.format.ago', ms)) return UNKNOWN;
    const minutes = Math.floor(Math.max(0, now - ms) / 60_000);
    if (minutes < 1) return 'just now';
    if (minutes < 60) return `${minutes} min ago`;
    const hours = Math.floor(minutes / 60);
    return hours < 24 ? `${hours} h ago` : `${Math.floor(hours / 24)} d ago`;
}

/**
 * `when` in a strftime `format` (GLib's, localized): `when` is ms since the epoch, or a
 * `'YYYY-MM-DD'` date, read as that day's local midnight. `timezone` is an IANA name, for an
 * instant; local time by default.
 *
 * @param {number | string | null} when
 * @param {string} format
 * @param {{ timezone?: string }} [opts]
 */
export function time(when, format, opts = {}) {
    argument('bar.format.time', string, format, 'the format');
    const { timezone = null } = check_options('bar.format.time', TIME_OPTIONS, opts);
    if (when == null) return UNKNOWN;
    argument('bar.format.time', instant, when, 'when');
    if (typeof when === 'string')
        return host.format_time(format, local_midnight(when) * 1000, null);
    return host.format_time(format, Math.floor(when) * 1000, timezone);
}

/**
 * An IANA time zone GLib knows: a check.
 *
 * @param {unknown} v
 * @returns {string | null}
 */
export function time_zone(v) {
    const expected = "an IANA time zone, such as 'Europe/Berlin'";
    if (typeof v !== 'string') return expected;
    try {
        host.format_time('', 0, v);
        return null;
    } catch {
        return expected;
    }
}

const TIME_OPTIONS = { timezone: time_zone };

/**
 * A check.
 *
 * @param {unknown} v
 * @returns {string | null}
 */
function instant(v) {
    if (typeof v === 'number' && Number.isFinite(v)) return null;
    if (typeof v === 'string' && !Number.isNaN(local_midnight(v))) return null;
    return "ms since the epoch, or a date like '2026-12-09'";
}

/**
 * `'YYYY-MM-DD'` as ms since the epoch at that day's local midnight; NaN if it isn't such a day.
 *
 * @param {string} date
 */
function local_midnight(date) {
    const match = /^(\d{4})-(\d{2})-(\d{2})$/.exec(date);
    if (!match) return Number.NaN;
    const [y, m, d] = match.slice(1).map(Number);
    const day = new Date(y, m - 1, d);
    // Date rolls 2026-02-30 over into March.
    return day.getMonth() === m - 1 && day.getDate() === d ? day.getTime() : Number.NaN;
}

/**
 * Whether `v` is a number, not `null`; anything else throws, naming `api`.
 *
 * @param {string} api
 * @param {unknown} v
 * @returns {v is number}
 */
function known(api, v) {
    argument(api, optional_number, v);
    return v != null;
}
