// Signals (api.md, "Reactivity"), on alien-signals (vendor/). Its graph does the tracking: a
// derive or an effect subscribes to what it reads, sets mark what depends on them, and derives
// are pulled, so nothing sees a mix of old and new values. Lunebar adds `Object.is` equality for
// sets, keeping a derive's last value when it throws, sets in derives and effects as errors, and
// the flush (flush.js). A derive is only an alien computed while something reads it; read with
// nothing subscribing, it runs its function untracked instead, so an unread derive never keeps a
// source (or a service's feed) running and is never kept alive by what it reads.
import { argument, computation } from './arguments.js';
import { open_batch } from './flush.js';
import { report } from './report.js';
import { computed, getActiveSub, setActiveSub, signal } from './vendor/alien-signals/index.mjs';
import { call_site, error_at } from './widgets/site.js';

/** @type {object | null} the derive or effect running now, where setting signals is an error */
let observer = null;

/**
 * A reactive value (api.md, "Reactivity"): `get()` reads it and subscribes the computation running
 * now, `peek()` reads it without subscribing. `State`, `Derive` and sources are signals.
 *
 * @template [T=any]
 */
export class Signal {
    /** @type {T} set by each subclass's constructor */
    value = /** @type {T} */ (/** @type {unknown} */ (null));

    /**
     * The current value; subscribes the running derive or effect.
     *
     * @returns {T}
     */
    get() {
        return this.value;
    }

    /**
     * The current value, without subscribing.
     *
     * @returns {T}
     */
    peek() {
        return untracked(() => this.get());
    }

    /**
     * A signal of `fn(value)`: `bar.derive(() => fn(s.get()))`.
     *
     * @template U
     * @param {(value: T) => U} fn
     * @returns {Derive<U>}
     */
    map(fn) {
        argument('signal.map', computation, fn);
        return new Derive(() => fn(this.get()), call_site());
    }

    /**
     * A signal of `a` while this one is truthy, else `b`.
     *
     * @template A, B
     * @param {A} a
     * @param {B} b
     * @returns {Derive<A | B>}
     */
    choose(a, b) {
        return new Derive(() => (this.get() ? a : b));
    }

    /**
     * Resolves with a fresh value; plain signals always have one.
     *
     * @returns {Promise<T>}
     */
    ready() {
        return Promise.resolve(this.peek());
    }
}

/**
 * A signal that holds what was set: a state, or a source's latest value.
 *
 * @template [T=any]
 * @extends {Signal<T>}
 */
export class Cell extends Signal {
    /** @param {T} init */
    constructor(init) {
        super();
        this.value = init;
        this.cell = signal(init);
    }

    /** @returns {T} */
    get() {
        return this.cell();
    }

    /** @returns {T} */
    peek() {
        return this.value;
    }

    /**
     * Sets the value and marks what depends on it, unless it's `Object.is` the old one.
     *
     * @param {T} value
     */
    write(value) {
        if (observer !== null) {
            throw new Error(
                "a signal can't be set inside a derive, property or effect (before a yield): " +
                    'derive the value instead, or set it from an event handler',
            );
        }
        if (Object.is(this.value, value)) return;
        this.value = value;
        open_batch();
        this.cell(value);
    }
}

/**
 * A writable signal: `bar.state(init)`. A service's writable field has the same `set`, `update`
 * and `toggle` (feed.js).
 *
 * @template [T=any]
 * @extends {Cell<T>}
 */
export class State extends Cell {
    /** @param {T} value */
    set(value) {
        this.write(value);
    }

    /** @param {(value: T) => T} fn */
    update(fn) {
        this.set(fn(this.peek()));
    }

    /** Sets a boolean to its opposite. */
    toggle() {
        // A boolean state: toggle is for those.
        this.set(/** @type {T} */ (!this.peek()));
    }
}

const RETURNED_PROMISE =
    'a derive returned a Promise, which it would hold as its value: for work that waits, use ' +
    'bar.poll, or bar.effect setting a state';

/**
 * A read-only signal computed from others, cached while subscribed: `bar.derive(fn)`.
 *
 * @template [T=any]
 * @extends {Signal<T>}
 */
export class Derive extends Signal {
    /**
     * @param {() => T} fn
     * @param {import('./report.js').Site | null} [site] where config code made it, for errors
     */
    constructor(fn, site = null) {
        super();
        this.fn = fn;
        this.site = site;
        this.computed = computed(() => this.compute());
    }

    /** @returns {T} */
    get() {
        return getActiveSub() === undefined ? this.compute() : this.computed();
    }

    // A throw keeps the last value. It must not reach alien-signals, whose flush would drop the
    // effects still queued.
    compute() {
        try {
            const value = as_observer(this, this.fn);
            if (is_thenable(value)) throw error_at(this.site, RETURNED_PROMISE);
            // Through the base type: assigned here, `value` would read in JS as Derive's own field.
            /** @type {Signal<T>} */ (this).value = value;
            return value;
        } catch (e) {
            report(e, 'a derive');
            return this.value;
        }
    }
}

/**
 * `fn()` with `running` as the observer, for the check on sets.
 *
 * @template T
 * @param {object | null} running
 * @param {() => T} fn
 * @returns {T}
 */
export function as_observer(running, fn) {
    const previous = observer;
    observer = running;
    try {
        return fn();
    } finally {
        observer = previous;
    }
}

/**
 * `fn()`, with nothing it reads subscribed.
 *
 * @template T
 * @param {() => T} fn
 * @returns {T}
 */
export function untracked(fn) {
    const previous = setActiveSub(undefined);
    try {
        return as_observer(null, fn);
    } finally {
        setActiveSub(previous);
    }
}

/**
 * @param {unknown} value
 * @returns {value is PromiseLike<unknown>}
 */
export function is_thenable(value) {
    return typeof (/** @type {any} */ (value)?.then) === 'function';
}

/**
 * A prop's value as a signal: a signal as it is, a function as a derive, a plain value as a
 * signal that never changes.
 *
 * @param {unknown} v
 * @returns {Signal}
 */
export function as_signal(v) {
    if (v instanceof Signal) return v;
    if (typeof v === 'function') return new Derive(/** @type {() => unknown} */ (v));
    return new Derive(() => v);
}

/**
 * `v` read through: a signal's value, tracked, else `v`.
 *
 * @param {unknown} v
 */
export function value_of(v) {
    return v instanceof Signal ? v.get() : v;
}

/**
 * `v` read through without tracking: a signal's value, else `v`.
 *
 * @param {unknown} v
 */
export function peek_of(v) {
    return v instanceof Signal ? v.peek() : v;
}

/**
 * What asks for a new value of `signal`: `fn` when given, else the signal's own `set`. Throws,
 * naming `api`'s `option`, when there is no `fn` and the signal isn't writable.
 *
 * @param {Signal} signal
 * @param {((v: any) => unknown) | undefined} fn
 * @param {string} api `'w.toggle'`
 * @param {string} option `'on_toggle'`
 * @returns {(v: any) => unknown}
 */
export function setter(signal, fn, api, option) {
    if (fn) return fn;
    // Writable signals (a State, a service's writable field) have `set`; a Derive hasn't.
    const { set } = /** @type {{ set?: (v: unknown) => unknown }} */ (signal);
    if (!set) throw new Error(`${api}: give ${option}, or a writable signal to set`);
    return (v) => set.call(signal, v);
}

/**
 * `set`, skipping null and the value `signal` already has.
 *
 * @param {Signal} signal
 * @param {(v: any) => unknown} set
 * @returns {(v: unknown) => unknown}
 */
export function changing(signal, set) {
    return (v) => (v !== null && v !== signal.peek() ? set(v) : undefined);
}
