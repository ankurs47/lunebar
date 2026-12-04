// Owners (api.md, "Ownership and disposal"): every computation, source and task belongs to the
// owner current when it was made, and disposing an owner disposes everything under it. The current
// owner is a global, set while Lunebar runs code for an owner; after an `await` it is lost, which
// is why code that waits more than once is a generator (task.js).
import Gio from 'gi://Gio';
import { report } from './report.js';

/** @type {Owner | null} */
let current = null;

export class Owner {
    /** @type {Owner | null} */
    #parent;
    /** @type {Set<Owner>} */
    #children = new Set();
    /** @type {(() => void)[]} */
    #cleanups = [];
    /** @type {Gio.Cancellable | null} */
    #cancellable = null;
    disposed = false;

    /** @param {Owner | null} parent */
    constructor(parent = current) {
        this.#parent = parent;
        parent?.#children.add(this);
    }

    /**
     * The cancellable the Vala calls made for this owner take, cancelled when it is cleared or
     * disposed. Made on first use; a cleared owner (an effect's next run) gets a fresh one.
     */
    get cancellable() {
        this.#cancellable ??= new Gio.Cancellable();
        if (this.disposed) this.#cancellable.cancel();
        return this.#cancellable;
    }

    /**
     * Runs `fn` when this owner is cleared or disposed, or at once if it already is disposed.
     * Returns a function that forgets `fn`, for work that finishes before its owner does.
     *
     * @param {() => void} fn
     */
    on_cleanup(fn) {
        if (this.disposed) {
            run_cleanup(fn);
            return () => {};
        }
        this.#cleanups.push(fn);
        return () => {
            const i = this.#cleanups.indexOf(fn);
            if (i >= 0) this.#cleanups.splice(i, 1);
        };
    }

    /**
     * `fn()`, with this as the current owner.
     *
     * @template T
     * @param {() => T} fn
     * @returns {T}
     */
    run(fn) {
        const previous = current;
        current = this;
        try {
            return fn();
        } finally {
            current = previous;
        }
    }

    /** Disposes the children and runs the cleanups, newest first; the owner stays usable. */
    clear() {
        this.#cancellable?.cancel();
        this.#cancellable = null;
        for (const child of [...this.#children].reverse()) child.dispose();
        for (const fn of this.#cleanups.splice(0).reverse()) run_cleanup(fn);
    }

    dispose() {
        if (this.disposed) return;
        this.disposed = true;
        this.clear();
        this.#parent?.#children.delete(this);
    }
}

/** The owner of everything made at a module's top level; it lives as long as the process. */
export const root = new Owner(null);
current = root;

export function current_owner() {
    return /** @type {Owner} */ (current);
}

/**
 * Runs `fn` when the current owner is disposed, or before the effect running now runs again.
 *
 * @param {() => void} fn
 */
export function on_cleanup(fn) {
    current_owner().on_cleanup(fn);
}

/** @param {() => void} fn */
function run_cleanup(fn) {
    try {
        fn();
    } catch (e) {
        report(e, 'a cleanup');
    }
}
