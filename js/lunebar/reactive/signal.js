// Signals (api.md, "Reactivity"), on alien-signals (vendor/). Its graph does the tracking: a
// derive or an effect subscribes to what it reads, sets mark what depends on them, and derives
// are pulled, so nothing sees a mix of old and new values. Lunebar adds `Object.is` equality for
// sets, keeping a derive's last value when it throws, sets in derives and effects as errors, and
// the flush (flush.js). A derive is only an alien computed while something reads it; read with
// nothing subscribing, it runs its function untracked instead, so an unread derive never keeps a
// source (or a service's feed) running and is never kept alive by what it reads.

import { AbortError } from '../core/host.js';
import { report } from '../core/report.js';
import { call_site, error_at } from '../core/site.js';
import { describe } from '../core/util.js';
import { within } from '../core/within.js';
import {
    effect as alien_effect,
    computed,
    getActiveSub,
    setActiveSub,
    signal,
} from '../vendor/alien-signals/index.mjs';
import { open_batch } from './flush.js';
import { current_owner } from './owner.js';

/** Constructor names of the functions that don't return their result as it is. */
const WAITING = new Set(['AsyncFunction', 'GeneratorFunction', 'AsyncGeneratorFunction']);

/** @type {object | null} the derive or effect running now, where setting signals is an error */
let observer = null;

// How long `ready()` waits for a pending signal's first value (api.md).
const READY_TIMEOUT_S = 5;

/**
 * What a read of a pending signal throws inside a computation, and what a pending signal holds
 * (api.md, "Pending"). Not an Error: the derive, binding, effect or task running catches it and
 * waits, quietly.
 */
export const PENDING = Object.freeze({ pending: true });

/**
 * A signal with `set`, `update` and `toggle`: a State, a WritableView or a service's writable field.
 *
 * @template [T=any]
 * @typedef {Signal<T> & { set: (value: T) => unknown, update: (fn: (value: T) => T) => unknown, toggle: () => unknown }} Writable
 */

/** Marks a signal `is_writable` accepts: it has `set`, `update` and `toggle`. */
export const WRITABLE = Symbol('lunebar.writable');

/**
 * `value`, or a throw of PENDING inside a computation (undefined outside one) when it's PENDING.
 *
 * @template T
 * @param {T} value
 * @returns {T}
 */
function read(value) {
    if (value !== PENDING) return value;
    if (observer !== null) throw PENDING;
    return /** @type {T} */ (/** @type {unknown} */ (undefined));
}

/**
 * A reactive value (api.md, "Reactivity"): `get()` reads it and subscribes the computation running
 * now, `peek()` reads it without subscribing. `State`, `Derive` and sources are signals.
 *
 * @template [T=any]
 */
export class Signal {
    /** @internal @type {T} set by each subclass's constructor; PENDING while pending */
    value = /** @type {T} */ (/** @type {unknown} */ (PENDING));
    /** @type {Derive<boolean> | null} */
    #pending = null;

    /**
     * The current value; subscribes the running derive or effect.
     *
     * @returns {T}
     */
    get() {
        return read(this.value);
    }

    /**
     * The current value, without subscribing; undefined while pending.
     *
     * @returns {T}
     */
    peek() {
        return untracked(() => this.get());
    }

    /**
     * A signal of whether this one is pending: a read of it would throw PENDING. Made on first
     * access.
     *
     * @returns {Derive<boolean>}
     */
    get pending() {
        this.#pending ??= new Derive(() => {
            try {
                this.get();
                return false;
            } catch (e) {
                if (e === PENDING) return true;
                throw e;
            }
        });
        return this.#pending;
    }

    /**
     * A signal of `fn(value)`: `bar.derive(() => fn(s.get()))`.
     *
     * @template U
     * @param {(value: T) => U} fn
     * @returns {Derive<U>}
     */
    map(fn) {
        if (typeof fn !== 'function' || WAITING.has(fn.constructor.name)) {
            throw error_at(
                call_site(),
                'signal.map: expected a function that returns the value (for work that waits, ' +
                    `use bar.poll or bar.effect), got ${describe(fn)}`,
            );
        }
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
     * Resolves with the value: at once unless pending, else at the first value, rejecting after
     * READY_TIMEOUT_S.
     *
     * @returns {Promise<T>}
     */
    ready() {
        if (!this.pending.peek()) return Promise.resolve(this.peek());
        const owner = current_owner();
        if (owner.disposed) return Promise.reject(new AbortError());
        let stop = () => {};
        const set = new Promise((resolve) => {
            stop = untracked(() =>
                alien_effect(() => {
                    if (!this.pending.get()) resolve(this.peek());
                }),
            );
        });
        const late = new Error(`no value within ${READY_TIMEOUT_S} s`);
        return within(set, READY_TIMEOUT_S, late, owner).finally(() => stop());
    }
}

/**
 * A signal that holds what was set: a state, or a source's latest value.
 *
 * @template [T=any]
 * @extends {Signal<T>}
 */
export class Cell extends Signal {
    /** @internal @type {ReturnType<typeof signal<T>>} */
    cell;

    /** @param {T} init PENDING for a cell pending until its first write */
    constructor(init) {
        super();
        this.value = init;
        this.cell = signal(init);
    }

    /** @returns {T} */
    get() {
        return read(this.cell());
    }

    /** @returns {T} */
    peek() {
        return this.value === PENDING
            ? /** @type {T} */ (/** @type {unknown} */ (undefined))
            : this.value;
    }

    /**
     * Sets the value and marks what depends on it, unless it's `Object.is` the old one. A pending
     * cell stops being pending.
     *
     * @internal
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

    /**
     * Ends the pending, if nothing has been set.
     *
     * @internal
     * @param {T} neutral
     */
    settle(neutral) {
        if (this.value === PENDING) this.write(neutral);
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
    // A getter, not a field: a field would take a slot in every state.
    /** @returns {true} */
    get [WRITABLE]() {
        return true;
    }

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
    /** @internal @type {() => T} */
    fn;
    /** @internal @type {import('../core/report.js').Site | null} */
    site;
    /** @internal @type {(() => T) | undefined} made at the first read by a computation */
    computed;

    /**
     * @internal
     * @param {() => T} fn
     * @param {import('../core/report.js').Site | null} [site] where config code made it, for errors
     */
    constructor(fn, site = null) {
        super();
        this.fn = fn;
        this.site = site;
    }

    /** @returns {T} */
    get() {
        if (getActiveSub() === undefined) return read(this.compute());
        // Not in the constructor: a derive nothing reads never needs its graph node, which with
        // its closure is over half the derive's memory.
        this.computed ??= computed(() => this.compute());
        return read(this.computed());
    }

    // A throw keeps the last value, and a pending read leaves the derive pending: neither may
    // reach alien-signals, whose flush would drop the effects still queued.
    /** @internal */
    compute() {
        try {
            const value = as_observer(this, this.fn);
            if (is_thenable(value)) throw error_at(this.site, RETURNED_PROMISE);
            // Through the base type: assigned here, `value` would read in JS as Derive's own field.
            /** @type {Signal<T>} */ (this).value = value;
            return value;
        } catch (e) {
            if (e === PENDING) /** @type {Signal<unknown>} */ (this).value = PENDING;
            else report(e, 'a derive');
            return this.value;
        }
    }
}

/**
 * A signal that can be set, whatever holds the value: `set`, `update` and `toggle` as a State's,
 * with `write(value)` doing the setting (a service's request, a D-Bus property set). The value
 * is `source`'s, so it moves when `source` does, not when `write` is called.
 *
 * @template [T=any]
 * @template [R=unknown] what `write` returns, and so `set`
 * @extends {Derive<T>}
 */
export class WritableView extends Derive {
    /** @returns {true} */
    get [WRITABLE]() {
        return true;
    }

    /** @internal @type {(value: T) => R} */
    write_through;

    /**
     * @param {Signal<T>} source
     * @param {(value: T) => R} write
     */
    constructor(source, write) {
        super(() => source.get());
        this.write_through = write;
    }

    /**
     * @param {T} value
     * @returns {R} what `write` returned
     */
    set(value) {
        return this.write_through(value);
    }

    /** @param {(value: T) => T} fn */
    update(fn) {
        return this.set(fn(this.peek()));
    }

    /** Sets a boolean to its opposite. */
    toggle() {
        return this.set(/** @type {T} */ (!this.peek()));
    }
}

/**
 * A read-only view of `signal`: the same value, without `set`.
 *
 * @template T
 * @param {Signal<T>} signal
 * @returns {Derive<T>}
 */
export function read_only(signal) {
    return new Derive(() => signal.get());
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
    if (!is_writable(signal))
        throw new Error(`${api}: give ${option}, or a writable signal to set`);
    return (v) => signal.set(v);
}

/**
 * Whether `v` is a writable signal: one marked WRITABLE (a State, a WritableView, a service's
 * writable field, a writable `fields()` field). A Derive and a read-only `Field` aren't, whatever
 * methods they have.
 *
 * @param {unknown} v
 * @returns {v is Writable}
 */
export function is_writable(v) {
    return v instanceof Signal && /** @type {{ [WRITABLE]?: true }} */ (v)[WRITABLE] === true;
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
