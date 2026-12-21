// Pure duration parsing (api.md, "Time and polling"): seconds as a non-negative number or a string
// with a unit (`'500ms'`, `'5s'`, `'2m'`, `'1h'`).

const UNITS = { ms: 0.001, s: 1, m: 60, h: 3600 };

/**
 * @param {number | string} duration
 * @returns {number} seconds
 */
export function seconds(duration) {
    if (typeof duration === 'number' && duration >= 0) return duration;
    const match = /^(\d+(?:\.\d+)?)(ms|s|m|h)$/.exec(String(duration));
    if (!match) {
        throw new Error(
            `'${duration}' isn't a duration: give seconds, or '500ms', '5s', '2m', '1h'`,
        );
    }
    return Number(match[1]) * UNITS[/** @type {keyof typeof UNITS} */ (match[2])];
}
