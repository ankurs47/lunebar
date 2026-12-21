// Owners (api.md, "Ownership and disposal"): every computation, source and task belongs to the
// owner current when it was made, and disposing an owner disposes everything under it. The current
// owner is a global, set while Lunebar runs code for an owner; after an `await` it is lost, which
// is why code that waits more than once is a generator (task.js).

import { AbortError, host } from '../core/host.js';
import { set_log_source } from '../core/log_context.js';
import { log_config, report } from '../core/report.js';
import { call_site, error_at } from '../core/site.js';
import { describe } from '../core/util.js';

/** @type {Owner | null} */
let current = null;

/**
 * What everything made while it is current belongs to: computations, sources, tasks, widgets and
 * child owners. Disposing it disposes them, newest first.
 */
export class Owner {
    /** @type {Owner | null} */
    #parent;
    // The three below are made when first needed: most owners (an effect, a widget's) have no
    // children, cleanups or provided values, and an empty Set or Map is hundreds of bytes (#131).
    /** @type {Set<Owner> | null} */
    #children = null;
    /** @type {(() => void)[] | null} */
    #cleanups = null;
    /** @type {Map<symbol, unknown> | null} */
    #provided = null;
    /** @type {number} the cancel token's handle; 0 until made */
    #token = 0;
    disposed = false;
    /** @type {string | null} */
    service;

    /**
     * @param {Owner | null} parent
     * @param {string | null} service the custom service whose code this owner runs, which its
     *   logs are filed under; without one, the parent's
     */
    constructor(parent = current, service = null) {
        this.#parent = parent;
        this.service = service ?? parent?.service ?? null;
        // Born under a disposed parent, which will never dispose it: dead on arrival, and not
        // added to a set nothing will walk.
        if (parent?.disposed) this.disposed = true;
        else if (parent) parent.#adopt(this);
    }

    /** @param {Owner} child */
    #adopt(child) {
        this.#children ??= new Set();
        this.#children.add(child);
    }

    /**
     * Makes `value` the answer to `context(key)` for this owner and everything under it, until it
     * is cleared or disposed.
     *
     * @template T
     * @param {symbol} key
     * @param {T} value
     */
    provide(key, value) {
        // A disposed owner is never cleared again, so it would keep `value` for good.
        if (this.disposed) return;
        this.#provided ??= new Map();
        this.#provided.set(key, value);
    }

    /**
     * What the nearest owner at or above this one `provide`d for `key`.
     *
     * @template T
     * @param {symbol} key
     * @returns {T | undefined}
     */
    context(key) {
        /** @type {Owner | null} */
        let owner = this;
        while (owner) {
            // The cast: a key is provided with the one type its callers ask for.
            if (owner.#provided?.has(key)) return /** @type {T} */ (owner.#provided.get(key));
            owner = owner.#parent;
        }
        return undefined;
    }

    /**
     * `promise`, rejected with an AbortError as soon as this owner is cleared or disposed (at once,
     * if it already is disposed). It cancels nothing by itself: host calls take `token` for that.
     *
     * @template T
     * @param {Promise<T>} promise
     * @returns {Promise<T>}
     */
    race(promise) {
        if (this.disposed) {
            // As in the live path, a late rejection of `promise` is not left unhandled.
            promise.catch(() => {});
            return Promise.reject(new AbortError());
        }
        let forget = () => {};
        /** @type {Promise<never>} */
        const aborted = new Promise((_, reject) => {
            forget = this.on_cleanup(() => reject(new AbortError()));
        });
        return Promise.race([promise, aborted]).finally(forget);
    }

    /**
     * The cancel token the host calls made for this owner take, cancelled (freed) when it is
     * cleared or disposed. Made on first use; a cleared owner (an effect's next run) gets a fresh
     * one. A disposed owner has none: 0 would mean "no owner", so it makes one and cancels it.
     *
     * @returns {number}
     */
    get token() {
        if (this.#token === 0) this.#token = host.token();
        const token = this.#token;
        if (this.disposed) {
            host.free(token);
            this.#token = 0;
        }
        return token;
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
        this.#cleanups ??= [];
        const cleanups = this.#cleanups;
        cleanups.push(fn);
        return () => {
            const i = cleanups.indexOf(fn);
            if (i >= 0) cleanups.splice(i, 1);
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
        running++;
        try {
            return fn();
        } finally {
            running--;
            current = previous;
        }
    }

    /** Disposes the children and runs the cleanups, newest first; the owner stays usable. */
    clear() {
        if (this.#token !== 0) host.free(this.#token);
        this.#token = 0;
        this.#provided?.clear();
        for (const child of [...(this.#children ?? [])].reverse()) child.dispose();
        for (const fn of (this.#cleanups?.splice(0) ?? []).reverse()) {
            this.run(() => run_cleanup(fn));
        }
    }

    dispose() {
        if (this.disposed) return;
        this.disposed = true;
        this.clear();
        if (this.#parent) this.#parent.#children?.delete(this);
    }
}

/** The owner of everything made at a module's top level; it lives as long as the process. */
export const root = new Owner(null);
current = root;

/** The log source of the code running now: its custom service's name, else `config`. */
export function log_source() {
    return current?.service ?? 'config';
}

set_log_source(log_source);

/**
 * The owner things made now belong to: the root at a module's top level.
 *
 * @returns {Owner}
 */
export function current_owner() {
    if (loaded && running === 0 && current === root) warn_ownerless();
    return /** @type {Owner} */ (current);
}

/** How many `run`s are going: none, once the config has loaded, means no owner was set. */
let running = 0;
/** Whether the config has loaded, after which code at the root outside any `run` lost its owner. */
let loaded = false;
/** The `file:line`s already warned about. */
const warned = new Set();

/** Marks the config loaded: from now on, config code that makes something at the root is warned. */
export function config_loaded() {
    loaded = true;
}

/**
 * Warns, once per line, that config code is making something with no owner: almost always code
 * after an `await`, which lost the owner it started with, so what it makes is never stopped.
 */
function warn_ownerless() {
    const site = call_site();
    if (!site) return;
    const key = `${site.file}:${site.line}`;
    if (warned.has(key)) return;
    warned.add(key);
    log_config('warn', site.file, site.line, OWNERLESS);
}

const OWNERLESS =
    'made outside any owner (after an await?), so nothing will stop it: use function* and ' +
    'yield where it waits';

/**
 * Runs `fn` when the current owner is disposed, or before the effect running now runs again.
 *
 * @param {() => void} fn
 */
export function on_cleanup(fn) {
    if (typeof fn !== 'function') {
        throw error_at(call_site(), `bar.on_cleanup: expected a function, got ${describe(fn)}`);
    }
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
