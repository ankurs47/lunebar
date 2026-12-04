// Calls into Vala that end with their owner (api.md, "Ownership and disposal"): every `bar.*` call
// that waits goes through `abortable`, so disposing its owner (a dropdown closing, an effect's
// next run) cancels the Vala side and rejects the call with an AbortError at once.
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import { current_owner } from './owner.js';
import { AbortError } from './task.js';

/**
 * `start(cancellable)`'s Promise, tied to `owner`: it rejects with an AbortError as soon as the
 * owner is cleared or disposed (and the cancellable, which `start` passes to Vala, is cancelled).
 * A cancellation from Vala becomes an AbortError too.
 *
 * @template T
 * @param {(cancellable: Gio.Cancellable) => Promise<T>} start
 * @param {import('./owner.js').Owner} [owner] the current owner by default
 * @returns {Promise<T>}
 */
export function abortable(start, owner = current_owner()) {
    if (owner.disposed) return Promise.reject(new AbortError());
    let forget = () => {};
    const aborted = new Promise((_, reject) => {
        forget = owner.on_cleanup(() => reject(new AbortError()));
    });
    /** @type {Promise<T>} */
    let work;
    try {
        work = Promise.resolve(start(owner.cancellable)).catch(as_abort);
    } catch (e) {
        work = Promise.reject(e);
    }
    return /** @type {Promise<T>} */ (Promise.race([work, aborted]).finally(forget));
}

/**
 * Rethrows `e`, as an AbortError when it is GIO's cancellation.
 *
 * @param {unknown} e
 * @returns {never}
 */
function as_abort(e) {
    if (e instanceof GLib.Error && e.matches(Gio.IOErrorEnum, Gio.IOErrorEnum.CANCELLED)) {
        throw new AbortError();
    }
    throw e;
}
