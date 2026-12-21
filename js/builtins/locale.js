// One `locale` query, shared by the builtins that read the user's locale (`w.calendar`'s first
// weekday, `w.weather`'s units): asked once and its answer kept. If the caller that asked goes away before it
// answers, it is asked again once; if that is aborted too, the next caller asks.
import { AbortError, exec, state } from '../lunebar/api.js';

/**
 * @template T
 * @typedef {object} Query
 * @property {import('../lunebar/reactive/signal.js').State<T>} value
 * @property {boolean} asked
 */

/** @type {Map<string, Query<any>>} */
const queries = new Map();

/**
 * The answer of `locale <args>` as a signal, from `parse` of its output. When it fails, or `parse`
 * returns `undefined` (the output isn't recognized), it is `fallback` if given, else it stays
 * `init`: pending, when `init` is left out.
 *
 * @template T
 * @param {object} query
 * @param {string[]} query.args
 * @param {(stdout: string) => T | undefined} query.parse
 * @param {string} query.what for the log when it fails: `calendar: the first weekday`
 * @param {T} [query.init]
 * @param {T} [query.fallback]
 * @returns {import('../lunebar/reactive/signal.js').Signal<T>}
 */
export function locale_query({ args, parse, what, init, fallback }) {
    const key = args.join(' ');
    /** @type {Query<T>} */
    const query = queries.get(key) ?? { value: state(init), asked: false };
    queries.set(key, query);
    if (!query.asked) {
        query.asked = true;
        ask(query, args, parse, what, fallback);
    }
    return query.value;
}

/**
 * @template T
 * @param {Query<T>} query
 * @param {string[]} args
 * @param {(stdout: string) => T | undefined} parse
 * @param {string} what
 * @param {T | undefined} fallback
 * @param {boolean} [retry] whether an abort asks again once
 */
function ask(query, args, parse, what, fallback, retry = true) {
    exec(['locale', ...args], { timeout: 5 }).then(
        (r) => {
            const answer = parse(r.stdout);
            if (answer !== undefined) query.value.set(answer);
            else fail(query, what, 'unrecognized output', fallback);
        },
        (e) => {
            // The caller that asked went away. Ask again once, for whoever else shares the answer
            // (the retry runs outside that caller's owner); if that is aborted too (a reload or
            // shutdown), the next caller asks.
            if (e instanceof AbortError) {
                if (retry) ask(query, args, parse, what, fallback, false);
                else query.asked = false;
            } else fail(query, what, e?.reason ?? e, fallback);
        },
    );
}

/**
 * @template T
 * @param {Query<T>} query
 * @param {string} what
 * @param {unknown} why
 * @param {T | undefined} fallback
 */
function fail(query, what, why, fallback) {
    console.warn(`${what}: unknown (${why})`);
    if (fallback !== undefined) query.value.set(fallback);
}
