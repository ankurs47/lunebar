// Errors in config code that Lunebar called (a derive, an effect, a cleanup), logged at their file
// and line under the source `config`. The error widget and `.error` on widgets come with #91.

import { record_service_error } from '../services/errors.js';
import { AbortError, host } from './host.js';
import { log_source } from './log_context.js';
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
        const site = parse_frame(line);
        if (site) sites.push(site);
    }
    return sites;
}

const FRAME = /^\s*at (?:.* \()?(.+?):(\d+):(\d+)\)?$/;

/**
 * @param {string} line one line of a stack
 * @returns {Site | null}
 */
function parse_frame(line) {
    const m = FRAME.exec(line);
    return m ? { file: m[1], line: Number(m[2]), column: Number(m[3]) } : null;
}

/** The prefix of Lunebar's own JS layer, whose frames errors and logs skip to reach the user's. */
export const LAYER = 'lunebar:/lunebar/';
/** The built-in widgets' prefix: their frames are Lunebar's too. */
const BUILTINS = 'lunebar:/builtins/';

/**
 * The innermost frame of `stack` outside Lunebar's JS layer (the config's, or a built-in
 * widget's), or null when there is none.
 *
 * @param {string | undefined} stack
 * @returns {Site | null}
 */
export function user_frame(stack) {
    // Not `frames(stack).find(...)`: a widget, derive or effect makes one of these per call, and
    // parsing every frame took twice as long (13.5 us against 5.8 us a call, #131). Lunebar's own
    // frames, which come first, are skipped by a substring test; only the first other one is parsed.
    if (!stack) return null;
    // Lines are told apart by index, so a skipped frame costs no string.
    for (let start = 0; start < stack.length; ) {
        const newline = stack.indexOf('\n', start);
        const end = newline < 0 ? stack.length : newline;
        const layer = stack.indexOf(LAYER, start);
        const builtin = stack.indexOf(BUILTINS, start);
        if ((layer < 0 || layer >= end) && (builtin < 0 || builtin >= end)) {
            const site = parse_frame(stack.slice(start, end));
            if (site) return site;
        }
        start = end + 1;
    }
    return null;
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
 * Whether `e` is the end of a cancelled call: an AbortError, ours or the host's.
 *
 * @param {unknown} e
 */
export function is_abort(e) {
    return e instanceof AbortError;
}

/**
 * A rejection handler that ignores AbortErrors: whoever asked is gone, and nobody's left to read
 * an error.
 *
 * @param {(e: unknown) => void} handle
 * @returns {(e: unknown) => void}
 */
export function unless_aborted(handle) {
    return (e) => {
        if (!is_abort(e)) handle(e);
    };
}

/**
 * `e` as text: `Name: message`, then its stack when asked for and known.
 *
 * @param {unknown} e
 * @param {{ stack?: boolean }} [options]
 */
export function error_text(e, { stack = true } = {}) {
    if (!(e instanceof Error)) return String(e);
    const trace = stack && e.stack ? `\n${e.stack}`.trimEnd() : '';
    return `${e.name}: ${e.message}${trace}`;
}

/**
 * `e`'s message, or `e` as a string when it isn't an Error.
 *
 * @param {unknown} e
 */
export function message_of(e) {
    return e instanceof Error ? e.message : String(e);
}

/**
 * Logs `e`, thrown or rejected by `what` (`'an effect'`). An `AbortError` is the expected end of a
 * cancelled call, not a failure, so it isn't logged.
 *
 * @param {unknown} e
 * @param {string} what
 */
export function report(e, what) {
    if (is_abort(e)) return;
    const { file, line } = location(e);
    log_config('error', file, line, `${what} threw ${error_text(e)}`);
}

/**
 * Logs `message` under the source `config`, or the custom service whose code is running, at
 * `file:line` when known.
 *
 * @param {'debug' | 'info' | 'warn' | 'error'} level
 * @param {string | null} file a module name, shown relative to the config folder
 * @param {number} line
 * @param {string} message
 */
export function log_config(level, file, line, message) {
    const source = log_source();
    const shown = file ? display_name(file) : null;
    if (level === 'error' && source !== 'config')
        record_service_error(source, shown, line, message);
    host.log(level, source, null, shown, line, message);
}
