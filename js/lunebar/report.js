// Errors in config code that Lunebar called (a derive, an effect, a cleanup), logged at their file
// and line under the source `config`. The error widget and `.error` on widgets come with #91.
import { host } from './host.js';
import { display_name } from './paths.js';

/**
 * @typedef {object} Site
 * @property {string} file a module name
 * @property {number} line
 * @property {number} column
 */

/**
 * The frames of a QuickJS stack: `    at f (file:12:3)` or `    at file:12:3`.
 *
 * @param {string | undefined} stack
 * @returns {Site[]}
 */
export function frames(stack) {
    /** @type {Site[]} */
    const sites = [];
    for (const line of (stack ?? '').split('\n')) {
        const m = /^\s*at (?:.* \()?(.+?):(\d+):(\d+)\)?$/.exec(line);
        if (m) sites.push({ file: m[1], line: Number(m[2]), column: Number(m[3]) });
    }
    return sites;
}

/** The prefix of Lunebar's own JS layer, whose frames errors and logs skip to reach the user's. */
export const LAYER = 'lunebar:/lunebar/';

/**
 * The innermost frame of `stack` outside Lunebar's JS layer (the config's, or a built-in
 * widget's), or null when there is none.
 *
 * @param {string | undefined} stack
 * @returns {Site | null}
 */
export function user_frame(stack) {
    return frames(stack).find((f) => !f.file.startsWith(LAYER)) ?? null;
}

/**
 * Where `e` happened: the file and line Lunebar gave it (`error_at`), else its stack's top frame.
 *
 * @param {unknown} e
 * @returns {{ file: string | null, line: number }}
 */
export function location(e) {
    if (!(e instanceof Error)) return { file: null, line: 0 };
    const at = /** @type {{ fileName?: string, lineNumber?: number }} */ (e);
    if (at.fileName) return { file: at.fileName, line: at.lineNumber ?? 0 };
    const top = frames(e.stack)[0];
    return top ? { file: top.file, line: top.line } : { file: null, line: 0 };
}

/**
 * Logs `e`, thrown or rejected by `what` (`'an effect'`). An `AbortError` is the expected end of a
 * cancelled call, not a failure, so it isn't logged.
 *
 * @param {unknown} e
 * @param {string} what
 */
export function report(e, what) {
    if (e instanceof Error && e.name === 'AbortError') return;
    const { file, line } = location(e);
    const stack = e instanceof Error && e.stack ? `\n${e.stack}`.trimEnd() : '';
    const text = e instanceof Error ? `${e.name}: ${e.message}` : String(e);
    log_config('error', file, line, `${what} threw ${text}${stack}`);
}

/**
 * Logs `message` under the source `config`, at `file:line` when known.
 *
 * @param {'debug' | 'info' | 'warn' | 'error'} level
 * @param {string | null} file a module name, shown relative to the config folder
 * @param {number} line
 * @param {string} message
 */
export function log_config(level, file, line, message) {
    host.log(level, 'config', null, file ? display_name(file) : null, line, message);
}
