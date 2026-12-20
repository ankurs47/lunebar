// Where in the user's code a blueprint was made, so errors in its options point there
// (config.md, "Validation and lunebar check").
import { report, user_frame } from '../report.js';

/** @typedef {import('../report.js').Site} Site */

/**
 * Where config code called Lunebar: the stack is kept as it was and parsed only when a site is
 * read (an error, a warning), because widgets, derives and effects make one per call and parsing
 * cost ten times the capture. `file` is empty when Lunebar called itself.
 *
 * @implements {Site}
 */
class CallSite {
    /** @type {string | undefined} */
    #stack = new Error().stack;
    /** @type {Site | null | undefined} */
    #frame;

    /** @returns {Site | null} */
    #resolve() {
        if (this.#frame === undefined) {
            this.#frame = user_frame(this.#stack);
            this.#stack = undefined;
        }
        return this.#frame;
    }

    get file() {
        return this.#resolve()?.file ?? '';
    }

    get line() {
        return this.#resolve()?.line ?? 0;
    }

    get column() {
        return this.#resolve()?.column ?? 0;
    }
}

/**
 * The innermost frame of the current stack outside Lunebar's own JS layer, read when needed; its
 * `file` is empty when there is none.
 *
 * @returns {Site}
 */
export function call_site() {
    return new CallSite();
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
    if (!site?.file) return error;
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
