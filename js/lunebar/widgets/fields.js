// An item's fields as signals (widgets.md, `w.each` and `w.show`): `n.title` instead of
// `n.map(x => x.title)`. A field that holds a signal (a service's live item) is read through, and
// set through when that signal is writable; one that holds a function (a method) stays a
// function, calling the current item's.
import { as_signal, Derive, Signal, value_of } from '../signal.js';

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
    /** @type {Map<string, Field | ((...args: unknown[]) => unknown)>} */
    const cache = new Map();
    return new Proxy(Object.create(null), {
        get(_, key) {
            if (typeof key !== 'string') return undefined;
            let field = cache.get(key);
            if (!field) {
                field =
                    typeof signal.peek()?.[key] === 'function'
                        ? method(signal, key)
                        : new Field(signal, key);
                cache.set(key, field);
            }
            return field;
        },
    });
}

/** One field of an item's signal: pending while the item is. */
export class Field extends Derive {
    /**
     * @param {Signal} item
     * @param {string} key
     */
    constructor(item, key) {
        super(() => value_of(item.get()?.[key]));
        this.item = item;
        this.key = key;
    }

    /**
     * Sets the current item's field, when it holds a writable signal; nothing while the item is
     * pending or `null`.
     *
     * @param {unknown} value
     */
    set(value) {
        const item = this.item.peek();
        if (item == null) return;
        const field = item[this.key];
        // Writable signals (a State, a service's writable field) have `set`; a Derive hasn't.
        const set = field instanceof Signal && /** @type {{ set?: unknown }} */ (field).set;
        if (typeof set !== 'function') {
            throw new Error(`bar.fields: '${this.key}' isn't a writable signal`);
        }
        set.call(field, value);
    }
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
