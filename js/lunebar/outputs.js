// A bar's `output` value as a predicate over outputs (config.md, "Matching outputs"): a connector
// glob, an object of fields (each exact or a RegExp), a function, or a list of any of them.
import { a, ConfigError, closest, is_plain_object } from './config.js';
import { report } from './report.js';

/**
 * The fields an output is matched on, as the host reports them; unknown ones are empty strings.
 *
 * @typedef {{ connector: string, make: string, model: string, description: string }} Output
 */

/** @typedef {(output: Output) => boolean} OutputMatch */

const FIELDS = /** @type {const} */ (['connector', 'make', 'model', 'description']);

/**
 * @param {unknown} value the config's `output`; every output when undefined
 * @param {string} path where it is in the config, for errors (`bars.main.output`)
 * @returns {OutputMatch}
 */
export function output_match(value, path) {
    if (value === undefined) return () => true;
    if (typeof value === 'string') return glob_match(value);
    if (typeof value === 'function') return predicate_match(value);
    if (Array.isArray(value)) {
        const alternatives = value.map((v, i) => output_match(v, `${path}[${i}]`));
        return (output) => alternatives.some((m) => m(output));
    }
    if (is_plain_object(value)) return fields_match(value, path);
    throw new ConfigError(
        `${path}: expected a connector glob, { make, model, description, connector }, a function or a list, got ${a(value)}`,
    );
}

/**
 * A connector name with `*` as a wildcard: 'DP-1', 'DP-*', '*'.
 *
 * @param {string} glob
 * @returns {OutputMatch}
 */
function glob_match(glob) {
    const source = glob
        .split('*')
        .map((part) => part.replace(/[.+?^${}()|[\]\\]/g, '\\$&'))
        .join('.*');
    const re = new RegExp(`^${source}$`);
    return (output) => re.test(output.connector);
}

/**
 * Every field given matches, each exactly or by RegExp.
 *
 * @param {Record<string, unknown>} fields
 * @param {string} path
 * @returns {OutputMatch}
 */
function fields_match(fields, path) {
    /** @type {((output: Output) => boolean)[]} */
    const tests = [];
    for (const [name, value] of Object.entries(fields)) {
        if (!FIELDS.includes(/** @type {any} */ (name))) {
            const near = closest(name, [...FIELDS]);
            throw new ConfigError(
                `${path}.${name}: not a match field${near ? ` (did you mean '${near}'?)` : ''}`,
            );
        }
        const field = /** @type {keyof Output} */ (name);
        if (typeof value === 'string') tests.push((o) => o[field] === value);
        else if (value instanceof RegExp)
            tests.push((o) => new RegExp(value.source, value.flags).test(o[field]));
        else
            throw new ConfigError(
                `${path}.${name}: expected a string or a RegExp, got ${a(value)}`,
            );
    }
    return (output) => tests.every((t) => t(output));
}

/**
 * `fn(output)`; one that throws is reported and matches nothing.
 *
 * @param {Function} fn
 * @returns {OutputMatch}
 */
function predicate_match(fn) {
    return (output) => {
        try {
            return Boolean(fn(output));
        } catch (e) {
            report(e, 'an output function');
            return false;
        }
    };
}
