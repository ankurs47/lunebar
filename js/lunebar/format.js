// `bar.format` (api.md, "Reactivity"): the text built-ins show for common values, so a custom
// widget reads the same as a built-in. Each is a plain function of a number; an unknown value
// (`NaN`, `null`) is `'—'`.

const UNKNOWN = '—';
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
    let value = count;
    let unit = 0;
    while (Math.abs(value) >= 1024 && unit < BYTE_UNITS.length - 1) {
        value /= 1024;
        unit++;
    }
    const digits = unit > 0 && Math.abs(value) < 10 ? 1 : 0;
    return `${value.toFixed(digits)} ${BYTE_UNITS[unit]}`;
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
 * @param {number | null} v
 * @returns {v is number}
 */
function known(v) {
    return typeof v === 'number' && Number.isFinite(v);
}
