// A bar's `output` value as the Vala matcher that picks its outputs (config.md, "Matching
// outputs"): a connector glob, an object of fields, a function, or a list of any of them.
import GLib from 'gi://GLib';
import Lunebar from 'gi://Lunebar';
import { a, ConfigError, closest, is_plain_object } from './config.js';
import { report } from './report.js';

const FIELDS = {
    connector: Lunebar.OutputField.CONNECTOR,
    make: Lunebar.OutputField.MAKE,
    model: Lunebar.OutputField.MODEL,
    description: Lunebar.OutputField.DESCRIPTION,
};

/**
 * @param {unknown} value the config's `output`; every output when undefined
 * @param {string} path where it is in the config, for errors (`bars.main.output`)
 * @returns {Lunebar.OutputMatch}
 */
export function output_match(value, path) {
    if (value === undefined) return Lunebar.OutputMatch.all();
    if (typeof value === 'string') return new Lunebar.GlobMatch({ glob: value });
    if (typeof value === 'function') return predicate_match(value);
    if (Array.isArray(value)) {
        return Lunebar.AnyMatch.new(value.map((v, i) => output_match(v, `${path}[${i}]`)));
    }
    if (is_plain_object(value)) return fields_match(value, path);
    throw new ConfigError(
        `${path}: expected a connector glob, { make, model, description, connector }, a function or a list, got ${a(value)}`,
    );
}

/**
 * @param {Record<string, unknown>} fields
 * @param {string} path
 */
function fields_match(fields, path) {
    const match = new Lunebar.FieldsMatch();
    for (const [name, value] of Object.entries(fields)) {
        const field = FIELDS[/** @type {keyof typeof FIELDS} */ (name)];
        if (field === undefined) {
            const near = closest(name, Object.keys(FIELDS));
            throw new ConfigError(
                `${path}.${name}: not a match field${near ? ` (did you mean '${near}'?)` : ''}`,
            );
        }
        if (typeof value === 'string') match.add_exact(field, value);
        else if (value instanceof RegExp) match.add_regex(field, regex(value, `${path}.${name}`));
        else
            throw new ConfigError(
                `${path}.${name}: expected a string or a RegExp, got ${a(value)}`,
            );
    }
    return match;
}

/**
 * A JS RegExp as a GLib (PCRE2) one; the common syntax is the same.
 *
 * @param {RegExp} re
 * @param {string} path
 */
function regex(re, path) {
    let flags = GLib.RegexCompileFlags.DEFAULT;
    if (re.flags.includes('i')) flags |= GLib.RegexCompileFlags.CASELESS;
    if (re.flags.includes('m')) flags |= GLib.RegexCompileFlags.MULTILINE;
    if (re.flags.includes('s')) flags |= GLib.RegexCompileFlags.DOTALL;
    try {
        return GLib.Regex.new(re.source, flags, GLib.RegexMatchFlags.DEFAULT);
    } catch (e) {
        throw new ConfigError(`${path}: ${/** @type {Error} */ (e).message}`);
    }
}

/**
 * `fn(output)`, where `output` has `connector`, `make`, `model` and `description`; one that throws
 * is reported and matches nothing.
 *
 * @param {Function} fn
 */
function predicate_match(fn) {
    return Lunebar.PredicateMatch.new((output) => {
        try {
            return Boolean(fn(output));
        } catch (e) {
            report(e, 'an output function');
            return false;
        }
    });
}
