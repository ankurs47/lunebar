// Host calls that end with their owner (api.md, "Ownership and disposal"): every `bar.*` call that
// waits goes through `abortable`, so disposing its owner (a dropdown closing, an effect's next run)
// cancels the Rust side and rejects the call with an AbortError at once.
import { AbortError } from './host.js';
import { current_owner } from './owner.js';

/**
 * `start(token)`'s Promise, tied to `owner`: it rejects with an AbortError as soon as the owner is
 * cleared or disposed (and the token, which `start` passes to the host, is cancelled).
 *
 * @template T
 * @param {(token: number) => Promise<T>} start
 * @param {import('./owner.js').Owner} [owner] the current owner by default
 * @returns {Promise<T>}
 */
export function abortable(start, owner = current_owner()) {
    if (owner.disposed) return Promise.reject(new AbortError());
    let forget = () => {};
    /** @type {Promise<never>} */
    const aborted = new Promise((_, reject) => {
        forget = owner.on_cleanup(() => reject(new AbortError()));
    });
    /** @type {Promise<T>} */
    let work;
    try {
        work = Promise.resolve(start(owner.token));
    } catch (e) {
        work = Promise.reject(e);
    }
    return Promise.race([work, aborted]).finally(forget);
}
