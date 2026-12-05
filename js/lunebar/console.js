// `console` for config code (diagnostics.md, "Logging from JS"): QuickJS-ng has none. Messages go
// to the bar's log with the calling frame's `file:line`, under the source `config`, filtered by the
// log level like everything else. `%s`, `%d`, `%i`, `%f`, `%o`, `%O` and `%j` format as usual.
import { host } from './host.js';
import { display_name } from './paths.js';
import { frames } from './report.js';

const LAYER = 'lunebar:/lunebar/';

/** @type {Map<string, number>} */
const timers = new Map();

/**
 * Logs `args` at `level`, located at the first frame outside Lunebar's JS layer.
 *
 * @param {'debug' | 'info' | 'warn' | 'error'} level
 * @param {unknown[]} args
 */
function write(level, args) {
    const site = frames(new Error().stack).find((f) => !f.file.startsWith(LAYER));
    const file = site ? display_name(site.file) : null;
    host.log(level, 'config', null, file, site?.line ?? 0, format(args));
}

/**
 * The message `console.log(...args)` prints.
 *
 * @param {unknown[]} args
 * @returns {string}
 */
export function format(args) {
    if (args.length === 0) return '';
    const [first, ...rest] = args;
    if (typeof first !== 'string') return args.map((a) => inspect(a)).join(' ');
    const text = first.replace(/%([sdifoOj%])/g, (whole, kind) => {
        if (kind === '%') return '%';
        if (rest.length === 0) return whole;
        const value = rest.shift();
        if (kind === 's') return typeof value === 'string' ? value : inspect(value);
        if (kind === 'd' || kind === 'i') return String(Math.trunc(Number(value)));
        if (kind === 'f') return String(Number(value));
        return inspect(value);
    });
    return [text, ...rest.map((a) => inspect(a))].join(' ');
}

/**
 * A value as the console shows it: strings as they are at the top level, errors with their stack,
 * other values as JSON-like text; cycles and functions are named, not followed.
 *
 * @param {unknown} value
 * @param {number} [depth]
 * @param {Set<object>} [seen]
 * @returns {string}
 */
export function inspect(value, depth = 0, seen = new Set()) {
    if (typeof value === 'string') return depth === 0 ? value : JSON.stringify(value);
    if (typeof value === 'function') return `[function ${value.name || '(anonymous)'}]`;
    if (typeof value === 'bigint') return `${value}n`;
    if (typeof value === 'symbol' || value === undefined) return String(value);
    if (value === null || typeof value !== 'object') return String(value);
    if (value instanceof Error)
        return `${value.name}: ${value.message}${value.stack ? `\n${value.stack}`.trimEnd() : ''}`;
    if (seen.has(value)) return '[circular]';
    if (depth > 4) return Array.isArray(value) ? '[...]' : '{...}';
    seen.add(value);
    const inner = (/** @type {unknown} */ v) => inspect(v, depth + 1, seen);
    const text = Array.isArray(value)
        ? `[${value.map(inner).join(', ')}]`
        : `{ ${Object.entries(value)
              .map(([k, v]) => `${k}: ${inner(v)}`)
              .join(', ')} }`.replace('{  }', '{}');
    seen.delete(value);
    return text;
}

/** `console` as config code sees it; each method logs at the level its name says (`log` is info). */
export const console = {
    /** @param {...unknown} args */
    log: (...args) => write('info', args),
    /** @param {...unknown} args */
    info: (...args) => write('info', args),
    /** @param {...unknown} args */
    debug: (...args) => write('debug', args),
    /** @param {...unknown} args */
    warn: (...args) => write('warn', args),
    /** @param {...unknown} args */
    error: (...args) => write('error', args),
    /** @param {...unknown} args the stack follows the message */
    trace: (...args) => write('debug', [format(args), `\n${new Error().stack ?? ''}`.trimEnd()]),
    /** @param {string} [label] */
    time: (label = 'default') => {
        timers.set(label, Date.now());
    },
    /** @param {string} [label] */
    timeEnd: (label = 'default') => {
        const start = timers.get(label);
        timers.delete(label);
        if (start !== undefined) write('debug', [`${label}: ${Date.now() - start} ms`]);
    },
};

/** @type {any} */ (globalThis).console = console;
