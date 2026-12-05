// Where in the user's code a blueprint was made, so errors in its options point there
// (config.md, "Validation and lunebar check").
import { frames } from '../report.js';

const LUNEBAR_JS = 'lunebar:/lunebar/';

/** @typedef {import('../report.js').Site} Site */

/**
 * The innermost frame of the current stack outside Lunebar's own JS layer, or null when there is
 * none (Lunebar called itself).
 *
 * @returns {Site | null}
 */
export function call_site() {
    return frames(new Error().stack).find((f) => !f.file.startsWith(LUNEBAR_JS)) ?? null;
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
