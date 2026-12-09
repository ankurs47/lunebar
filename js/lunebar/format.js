// `bar.format` (api.md, "Reactivity"): the text built-ins show for common values, so a custom
// widget reads the same as a built-in. Each is a plain function of a number; `null` (a value that
// doesn't apply) is `''`.

import { scaled } from './units.js';

const UNKNOWN = '';
const BYTE_UNITS = ['B', 'KiB', 'MiB', 'GiB', 'TiB', 'PiB'];

/**
 * `level` as `'40%'`.
 *
 * @param {number | null} level
 */
export function percent(level) {
    return known(level) ? `${Math.round(level)}%` : UNKNOWN;
}

/**
 * `seconds` as `'2 h 10 min'`, `'40 min'` or `'1 h'`; at least a minute.
 *
 * @param {number | null} seconds
 */
export function duration(seconds) {
    if (!known(seconds)) return UNKNOWN;
    const minutes = Math.max(1, Math.round(seconds / 60));
    const [h, m] = [Math.floor(minutes / 60), minutes % 60];
    if (h === 0) return `${m} min`;
    return m === 0 ? `${h} h` : `${h} h ${m} min`;
}

/**
 * `count` bytes in binary units: `'512 B'`, `'1.5 GiB'`, `'12 GiB'` (one decimal below 10).
 *
 * @param {number | null} count
 */
export function bytes(count) {
    if (!known(count)) return UNKNOWN;
    return scaled(count, 1024, BYTE_UNITS, 10);
}

/**
 * `degrees` as `'45°C'`.
 *
 * @param {number | null} degrees
 */
export function celsius(degrees) {
    return known(degrees) ? `${Math.round(degrees)}°C` : UNKNOWN;
}

/**
 * How long before `now` the time `ms` was: `'just now'` under a minute, then `'5 min ago'`,
 * `'3 h ago'`, `'2 d ago'`. Both are ms since the epoch.
 *
 * @param {number | null} ms
 * @param {number} [now]
 */
export function ago(ms, now = Date.now()) {
    if (!known(ms)) return UNKNOWN;
    const minutes = Math.floor(Math.max(0, now - ms) / 60_000);
    if (minutes < 1) return 'just now';
    if (minutes < 60) return `${minutes} min ago`;
    const hours = Math.floor(minutes / 60);
    return hours < 24 ? `${hours} h ago` : `${Math.floor(hours / 24)} d ago`;
}

/**
 * @param {number | null} v
 * @returns {v is number}
 */
function known(v) {
    return v !== null && v !== undefined;
}
