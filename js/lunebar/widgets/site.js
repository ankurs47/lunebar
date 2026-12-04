// Where in the user's code a blueprint was made, so errors in its options point there
// (config.md, "Validation and lunebar check").

const LUNEBAR_JS = 'resource:///dev/lunebar/js/lunebar/';

/**
 * @typedef {object} Site
 * @property {string} file a URI
 * @property {number} line
 * @property {number} column
 */

/**
 * The innermost frame of the current stack outside Lunebar's own JS layer, or null when there is
 * none (Lunebar called itself).
 *
 * @returns {Site | null}
 */
export function call_site() {
    for (const frame of (new Error().stack ?? '').split('\n')) {
        const m = /@(.+):(\d+):(\d+)$/.exec(frame);
        if (m && !m[1].startsWith(LUNEBAR_JS)) {
            return { file: m[1], line: Number(m[2]), column: Number(m[3]) };
        }
    }
    return null;
}

/**
 * An error located at `site`, so the log and `lunebar check` name the user's line rather than
 * Lunebar's.
 *
 * @param {Site | null} site
 * @param {string} message
 */
export function error_at(site, message) {
    if (!site) return new Error(message);
    // SpiderMonkey's Error takes a file name and line after the message.
    const ErrorAt = /** @type {any} */ (Error);
    const error = /** @type {Error} */ (new ErrorAt(message, site.file, site.line));
    // Its stack is Lunebar's own frames; the site says all there is.
    Object.defineProperty(error, 'stack', { value: '' });
    return error;
}
