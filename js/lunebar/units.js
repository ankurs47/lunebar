// Sizes in units that step by a base, for `bar.format.bytes` and the network rates. Not in
// format.js: each of its exports is a `bar.format` and a meter's named format.

/**
 * `value` in the first of `units`, each `base` times the one before, that keeps it below `base`;
 * one decimal below `decimal_under`, but for the first unit.
 *
 * @param {number} value
 * @param {number} base
 * @param {readonly string[]} units
 * @param {number} decimal_under
 */
export function scaled(value, base, units, decimal_under) {
    let unit = 0;
    while (Math.abs(value) >= base && unit < units.length - 1) {
        value /= base;
        unit++;
    }
    const digits = unit > 0 && Math.abs(value) < decimal_under ? 1 : 0;
    return `${value.toFixed(digits)} ${units[unit]}`;
}
