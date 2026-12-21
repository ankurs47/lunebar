// Bounded waits on a Promise, abortable by an owner.
import { AbortError } from './host.js';

/**
 * `promise`, or a rejection with `error` if it hasn't settled within `limit` seconds, or with an
 * AbortError if `owner` is cleared or disposed first. However it ends, the timer and the owner's
 * cleanup are both released.
 *
 * @template T
 * @param {Promise<T> | T} promise
 * @param {number} limit
 * @param {Error} error
 * @param {{ disposed: boolean, on_cleanup: (fn: () => void) => () => void }} [owner]
 * @returns {Promise<T>}
 */
export function within(promise, limit, error, owner) {
    if (owner?.disposed) {
        // No timer for a caller that is gone; a late rejection of `promise` is not left unhandled.
        Promise.resolve(promise).catch(() => {});
        return Promise.reject(new AbortError());
    }
    /** @type {ReturnType<typeof setTimeout> | undefined} */
    let timer;
    let forget = () => {};
    /** @type {Promise<never>} */
    const ended = new Promise((_, reject) => {
        timer = setTimeout(() => reject(error), limit * 1000);
        if (owner) forget = owner.on_cleanup(() => reject(new AbortError()));
    });
    return Promise.race([promise, ended]).finally(() => {
        clearTimeout(timer);
        forget();
    });
}
