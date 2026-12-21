// An item's fields as signals (widgets.md, `w.each` and `w.show`): `n.title` instead of
// `n.map(x => x.title)`. A field that holds a signal (a service's live item) is read through, and
// set through when that signal is writable; one that holds a function (a method) stays a
// function, calling the current item's.
import { as_signal, Derive, is_writable, value_of, WritableView } from '../../reactive/signal.js';

/** @typedef {import('../../reactive/signal.js').Signal} Signal */

/**
 * A record whose every field is a cached signal of that field of `item`'s current value, or for
 * a method, a function calling it on the current value.
 *
 * @param {unknown} item a signal, a function (made into a derive) or a value
 * @returns {Record<string, any>} each field a `Field`, or a function for a method: which one
 *   depends on the item, so callers use it as they would the item's own field
 */
export function fields(item) {
    const signal = as_signal(item);
    /** @type {Map<string, Field | WritableView | ((...args: unknown[]) => unknown)>} */
    const cache = new Map();
    return new Proxy(Object.create(null), {
        get(_, key) {
            if (typeof key !== 'string') return undefined;
            let field = cache.get(key);
            if (!field) {
                field =
                    typeof signal.peek()?.[key] === 'function'
                        ? method(signal, key)
                        : field_of(signal, key);
                cache.set(key, field);
            }
            return field;
        },
    });
}

/** One field of an item's signal: pending while the item is. Read-only. */
export class Field extends Derive {
    /**
     * @param {Signal} item
     * @param {string} key
     */
    constructor(item, key) {
        super(() => value_of(item.get()?.[key]));
    }
}

/**
 * A field of an item whose field holds a writable signal, as that signal is writable: `set`
 * sets the current item's, and does nothing while the item is pending or `null`.
 *
 * @param {Signal} item
 * @param {string} key
 * @returns {WritableView}
 */
function writable_field(item, key) {
    return new WritableView(new Field(item, key), (value) => {
        const current = item.peek();
        if (current == null) return;
        const field = current[key];
        if (!is_writable(field)) throw new Error(`bar.fields: '${key}' isn't a writable signal`);
        field.set(value);
    });
}

/**
 * The signal of `key` of the item `item` holds now: writable when that is a writable signal. With
 * no item yet (pending, or `null` as a service's monitor is while there is none) it can't be told,
 * so it is writable, and `set` throws if the item that comes has no writable signal there.
 *
 * @param {Signal} item
 * @param {string} key
 * @returns {Field | WritableView}
 */
function field_of(item, key) {
    const current = item.peek();
    const writable = current == null || is_writable(current[key]);
    return writable ? writable_field(item, key) : new Field(item, key);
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
