// An item's fields as signals (widgets.md, `w.each` and `w.show`): `n.title` instead of
// `n.map(x => x.title)`. A field that holds a signal (a service's live item) is read through.
import { Derive, Signal } from '../signal.js';

/**
 * A record whose every field is a cached signal of that field of `signal`'s current value.
 *
 * @param {Signal} signal
 * @returns {Record<string, Signal>}
 */
export function fields(signal) {
    /** @type {Map<string, Signal>} */
    const cache = new Map();
    return new Proxy(Object.create(null), {
        get(_, key) {
            if (typeof key !== 'string') return undefined;
            let field = cache.get(key);
            if (!field) {
                field = new Derive(() => read(signal.get()?.[key]));
                cache.set(key, field);
            }
            return field;
        },
    });
}

/** @param {unknown} v */
function read(v) {
    return v instanceof Signal ? v.get() : v;
}
