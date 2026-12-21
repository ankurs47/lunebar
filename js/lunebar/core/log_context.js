// Ambient log-source lookup: `owner.js` registers the active owner's service name so `report.js`
// can file custom-service errors under their service without importing `owner.js`.

/** @type {() => string} */
let current_source = () => 'config';

/**
 * The log source for the code running now: `'config'`, or the custom service's name.
 *
 * @returns {string}
 */
export function log_source() {
    return current_source();
}

/**
 * @param {() => string} fn
 */
export function set_log_source(fn) {
    current_source = fn;
}
