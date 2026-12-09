// An item's fields as signals (widgets.md, `w.each` and `w.show`): `n.title` instead of
// `n.map(x => x.title)`. A field that holds a signal (a service's live item) is read through; one
// that holds a function (a method) stays a function, calling the current item's.
import { argument, signal as signal_check } from '../arguments.js';
import { Derive, Signal, value_of } from '../signal.js';

/**
 * A record whose every field is a cached signal of that field of `signal`'s current value, or for
 * a method, a function calling it on the current value.
 *
 * @param {Signal} signal
 * @returns {Record<string, any>} each field a `Signal`, or a function for a method: which one
 *   depends on the item, so callers use it as they would the item's own field
 */
export function fields(signal) {
    argument('bar.fields', signal_check, signal);
    /** @type {Map<string, Signal | ((...args: unknown[]) => unknown)>} */
    const cache = new Map();
    return new Proxy(Object.create(null), {
        get(_, key) {
            if (typeof key !== 'string') return undefined;
            let field = cache.get(key);
            if (!field) {
                field =
                    typeof signal.peek()?.[key] === 'function'
                        ? method(signal, key)
                        : derive(signal, key);
                cache.set(key, field);
            }
            return field;
        },
    });
}

/**
 * @param {Signal} signal
 * @param {string} key
 */
function derive(signal, key) {
    return new Derive(() => value_of(signal.get()?.[key]));
}

/**
 * The method `key` of the item `signal` holds when it's called.
 *
 * @param {Signal} signal
 * @param {string} key
 */
function method(signal, key) {
    return (/** @type {unknown[]} */ ...args) => {
        const item = signal.peek();
        return item?.[key]?.(...args);
    };
}
