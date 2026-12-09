// Checks on what public calls are given (api.md, "Conventions"): a bad argument throws at the
// caller's line, the message starting with the call's name (`bar.exec:`); unknown options are
// errors, with a suggestion. Failures of the work itself reject instead.
import { describe } from './checks.js';
import { a, did_you_mean, is_plain_object } from './config.js';
import { call_site, error_at } from './widgets/site.js';

/** @typedef {import('./checks.js').Check} Check */

/**
 * An error at the caller's line: `api: message`.
 *
 * @param {string} api `'bar.exec'`
 * @param {string} message
 */
export function argument_error(api, message) {
    return error_at(call_site(), `${api}: ${message}`);
}

/**
 * `value`, if it passes `check`; else throws at the caller's line: `api: name: expected …, got …`.
 *
 * @template T
 * @param {string} api
 * @param {string} name what the argument is: `'the command'`
 * @param {Check} check
 * @param {T} value
 * @returns {T}
 */
export function argument(api, name, check, value) {
    const expected = check(value);
    if (expected) throw argument_error(api, mismatch(name, expected, value));
    return value;
}

/**
 * `options` without the keys left `undefined`, checked: an object, of known keys only, each value
 * passing its check. Throws at `site`, naming `api` (`'w.label'`).
 *
 * @param {string} api
 * @param {Record<string, Check>} checks by option
 * @param {unknown} options
 * @param {import('./report.js').Site | null} [site] the caller's line by default
 * @returns {Record<string, any>}
 */
export function check_options(api, checks, options, site = call_site()) {
    if (!is_plain_object(options)) {
        throw error_at(site, `${api}: expected an object of options last, got ${a(options)}`);
    }
    const props = given(options);
    for (const [key, v] of Object.entries(props)) {
        if (!Object.hasOwn(checks, key)) {
            const hint = did_you_mean(key, Object.keys(checks));
            throw error_at(site, `${api}: '${key}' is not an option${hint}`);
        }
        const expected = checks[key](v);
        if (expected) throw error_at(site, `${api}: ${mismatch(`'${key}'`, expected, v)}`);
    }
    return props;
}

/**
 * `name: expected …, got …`.
 *
 * @param {string} name
 * @param {string} expected
 * @param {unknown} got
 */
export function mismatch(name, expected, got) {
    return `${name}: expected ${expected}, got ${describe(got)}`;
}

/**
 * The props that have a value: `undefined` counts as not given, so options can be passed on
 * (`{ visible: opts.visible }`).
 *
 * @param {Record<string, unknown>} props
 */
function given(props) {
    return Object.fromEntries(Object.entries(props).filter(([, v]) => v !== undefined));
}
