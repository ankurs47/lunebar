// Where in the user's code a blueprint was made, so errors in its options point there
// (config.md, "Validation and lunebar check").
import { report, user_frame } from '../report.js';

/** @typedef {import('../report.js').Site} Site */

/**
 * The innermost frame of the current stack outside Lunebar's own JS layer, or null when there is
 * none (Lunebar called itself).
 *
 * @returns {Site | null}
 */
export function call_site() {
    return user_frame(new Error().stack);
}

/**
 * An error located at `site`, so the log and `lunebar check` name the user's line rather than
 * Lunebar's.
 *
 * @param {Site | null} site
 * @param {string} message
 */
export function error_at(site, message) {
    const error = new Error(message);
    if (!site) return error;
    // Its stack is Lunebar's own frames; the site says all there is.
    Object.defineProperty(error, 'stack', {
        value: `    at ${site.file}:${site.line}:${site.column}`,
    });
    return Object.assign(error, { fileName: site.file, lineNumber: site.line });
}

/**
 * Logs `message` as an error at `site`, from `what` (`'a prop'`).
 *
 * @param {Site | null} site
 * @param {string} message
 * @param {string} what
 */
export function report_at(site, message, what) {
    report(error_at(site, message), what);
}
