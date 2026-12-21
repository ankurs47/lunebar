// Signals fed by work that runs only while something reads them (api.md, "Reactivity"):
// `bar.source`, and `bar.family` and `bar.history` built on it. Stopped, a source keeps its last
// value. A service's feeds (#102) are sources of several signals, built on the same idea.
//
// alien-signals has no hook for a signal's first and last subscriber, so a source counts its
// readers itself: each read inside a derive or effect makes a child effect under it, which
// alien-signals disposes when that reader runs again, stops, or (for a derive) loses its own
// last reader. The count reaching zero stops the source once the callback going on is over, since
// a re-run disposes its children before it reads again.

import { AbortError } from '../core/host.js';
import { argument, check_options } from '../validate/arguments.js';
import { any, callback, duration } from '../validate/checks.js';
import { effect as alien_effect, getActiveSub } from '../vendor/alien-signals/index.mjs';
import { effect } from './effect.js';
import { current_owner, Owner } from './owner.js';
import { as_signal, Cell, PENDING, untracked } from './signal.js';
import { STATUS, signal_phase } from './status_protocol.js';
/**
 * @template [T=any]
 * @typedef {import('./signal.js').Signal<T>} Signal
 */
import { call } from './task.js';
import { seconds, within } from './time.js';

// How long `ready()` waits for a stopped source's first value (api.md).
const READY_TIMEOUT_S = 5;

/**
 * @template [T=any]
 * @typedef {object} SourceOptions
 * @property {T} [init] the value before the first `set`; without it, pending until then
 * @property {(set: (value: T) => void) => unknown} start runs under the source's own owner
 *   while anything subscribes; may be a generator
 * @property {number | string} [linger] how long it keeps running after the last subscriber goes
 * @property {() => void} [on_stop] called when it stops, for `family`
 */

/**
 * The derives, effects and other holders reading something: `on_first` runs as the count leaves
 * zero, `on_last` once it is back at zero after the callback going on; they alternate.
 */
export class Readers {
    count = 0;
    /** Whether `on_first` ran and `on_last` hasn't since. */
    #held = false;
    /** Whether a check for no readers is waiting for the callback to end. */
    #check_queued = false;

    /**
     * @param {() => void} on_first
     * @param {() => void} on_last
     */
    constructor(on_first, on_last) {
        this.on_first = on_first;
        this.on_last = on_last;
    }

    /** Counts the computation running now as a reader; false outside one. */
    read() {
        if (getActiveSub() === undefined) return false;
        alien_effect(() => this.add());
        return true;
    }

    /** One more reader; returns what counts it out. */
    add() {
        if (this.count++ === 0 && !this.#held) {
            this.#held = true;
            this.on_first();
        }
        return () => {
            if (--this.count > 0 || this.#check_queued) return;
            this.#check_queued = true;
            // A re-run disposes its children before it reads again, so wait for it to end.
            Promise.resolve().then(this.#last_if_unread);
        };
    }

    #last_if_unread = () => {
        this.#check_queued = false;
        if (this.count > 0 || !this.#held) return;
        this.#held = false;
        this.on_last();
    };
}

/**
 * A read-only signal whose `start(set)` runs while anything subscribes: `bar.source(opts)`.
 *
 * @template [T=any]
 * @extends {Cell<T>}
 */
export class Source extends Cell {
    /** @internal @type {Owner | null} the running start's owner */
    running = null;
    /** @internal Whether a value was set since it started. */
    fresh = false;
    /** @internal @type {Cell<number> | null} made when a `history` first samples the source */
    update_count = null;
    /** @internal */
    linger_timer = 0;
    /** @internal The derives, effects and `ready()` calls reading it. */
    readers = new Readers(
        () => this.observed(),
        () => this.unobserved(),
    );
    /** @internal @type {Set<() => void>} `ready()` calls waiting for the next set */
    waiters = new Set();
    /** @internal @type {SourceOptions<T>['start']} */
    start;
    /** @internal @type {number} seconds */
    linger;
    /** @internal @type {SourceOptions<T>['on_stop']} */
    on_stop;
    /** @internal @type {Owner} */
    parent;

    /**
     * @internal
     * @param {SourceOptions<T>} opts
     */
    constructor({ init, start, linger = 0, on_stop }) {
        // Pending until the first set when no `init` is given, as api.md says.
        super(init === undefined ? /** @type {T} */ (/** @type {unknown} */ (PENDING)) : init);
        this.start = start;
        this.linger = seconds(linger);
        this.on_stop = on_stop;
        this.parent = current_owner();
        // A linger timer outlives nothing: it is stopped with the owner the source was made under.
        // Weak: the owner's cleanup must not keep an unread source alive.
        const weak = new WeakRef(this);
        this.parent.on_cleanup(() => weak.deref()?.release());
    }

    /** @internal Stops now, running or lingering, as the owner the source belongs to goes. */
    release() {
        if (this.linger_timer) clearTimeout(this.linger_timer);
        this.linger_timer = 0;
        if (this.running) this.stop();
    }

    /** @internal @param {T} value */
    set = (value) => {
        this.fresh = true;
        this.write(value);
        this.update_count?.write(this.update_count.peek() + 1);
        const waiters = [...this.waiters];
        this.waiters.clear();
        for (const resolve of waiters) resolve();
    };

    get() {
        this.readers.read();
        return super.get();
    }

    /** @returns {import('./status_protocol.js').StatusReport} a plain source never fails */
    [STATUS]() {
        const error = () => null;
        return { phase: signal_phase(this, error), error, failed_at: () => null };
    }

    /** @internal */
    observed() {
        if (this.linger_timer) {
            clearTimeout(this.linger_timer);
            this.linger_timer = 0;
        }
        if (this.running) return;
        const running = new Owner(this.parent);
        this.running = running;
        // Untracked: the subscriber may be a derive, in which sets are errors, and `start`'s
        // reads aren't the subscriber's.
        // A run that was stopped (and may have been replaced) sets nothing: late sets are dropped.
        const set = (/** @type {T} */ value) => {
            if (!running.disposed) this.set(value);
        };
        untracked(() => call(running, 'a source', this.start, set));
    }

    /** @internal */
    unobserved() {
        // A timer set after the parent's cleanup ran would never be cleared.
        if (this.linger === 0 || this.parent.disposed) this.stop();
        else this.linger_timer = setTimeout(() => this.stop(), this.linger * 1000);
    }

    /** @internal */
    stop() {
        this.linger_timer = 0;
        this.running?.dispose();
        this.running = null;
        this.fresh = false;
        this.on_stop?.();
    }

    /** Resolves with a fresh value: at once while running with one, else after starting. */
    ready() {
        if (this.running && this.fresh) return Promise.resolve(this.value);
        const owner = current_owner();
        // Not woken for a caller that is gone.
        if (owner.disposed) return Promise.reject(new AbortError());
        const release = this.readers.add();
        if (this.fresh) {
            release();
            return Promise.resolve(this.value);
        }
        let done = () => {};
        const set = new Promise((resolve) => {
            done = () => resolve(this.value);
            this.waiters.add(done);
        });
        const late = new Error(`no value within ${READY_TIMEOUT_S} s`);
        return within(set, READY_TIMEOUT_S, late, owner).finally(() => {
            this.waiters.delete(done);
            release();
        });
    }
}

/**
 * `bar.source(start, { init, linger })`.
 *
 * @template T
 * @param {SourceOptions<T>['start']} start
 * @param {{ init?: T, linger?: number | string }} [opts]
 * @returns {Source<T>}
 */
export function source(start, opts = {}) {
    argument('bar.source', callback, start);
    return new Source({
        ...check_options('bar.source', { init: any, linger: duration }, opts),
        start,
    });
}

/**
 * `bar.family(make, { linger })`: a function of a key that returns one shared signal per key. The
 * first read of a key's signal runs `make(...key)` under the owner `family` was called in; the
 * signal is forgotten `linger` after its last subscriber goes.
 *
 * @template {unknown[]} K
 * @template R
 * @param {(...key: K) => Signal<R>} make
 * @param {{ linger?: number | string }} [opts]
 * @returns {(...key: K) => Source<R>}
 */
export function family(make, opts = {}) {
    argument('bar.family', callback, make);
    const { linger = 0 } = check_options('bar.family', { linger: duration }, opts);
    const owner = current_owner();
    /** @type {Map<string, Source>} */
    const signals = new Map();
    const get = (/** @type {any[]} */ ...key) => {
        const id = JSON.stringify(key);
        let signal = signals.get(id);
        if (!signal) {
            signal = owner.run(() => keyed(make, key, linger, () => signals.delete(id)));
            signals.set(id, signal);
        }
        return signal;
    };
    families.add(get);
    return get;
}

/** The functions `family` made: they read signals, so a service's `available` doesn't gate them. */
export const families = new WeakSet();

/**
 * @param {(...key: any[]) => Signal} make
 * @param {any[]} key
 * @param {number | string} linger
 * @param {() => void} forget
 */
function keyed(make, key, linger, forget) {
    const start = (/** @type {(value: any) => void} */ set) => {
        const made = make(...key);
        effect(() => copy(made.get(), set));
    };
    return new Source({ start, linger, on_stop: forget });
}

/**
 * `bar.history(value, n)`: a signal of the last `n` values of `value` (a signal, a function made
 * into a derive, or a value), oldest first, gathered while it is read. A source's every update is
 * recorded, a repeat of the last value too, so a sampled source gives one point per tick; any
 * other signal, a derive of a source included, records when it changes.
 *
 * @template T
 * @param {import('./signal.js').Signal<T> | (() => T) | T} value
 * @param {number} n
 * @returns {Source<T[]>}
 */
export function history(value, n) {
    argument('bar.history', count, n, 'n');
    const signal = /** @type {import('./signal.js').Signal<T>} */ (as_signal(value));
    // Typed here: `start` reads `values`, a cycle older tsc can't infer through.
    /** @type {Source<T[]>} */
    const values = new Source({
        init: /** @type {T[]} */ ([]),
        start: (set) =>
            effect(() => {
                const latest = sample(signal);
                copy([...values.peek(), latest].slice(-n), set);
            }),
    });
    return values;
}

/**
 * The signal's value, tracking each update of a source and not only a change of its value.
 *
 * @template T
 * @param {import('./signal.js').Signal<T>} signal
 * @returns {T}
 */
function sample(signal) {
    if (signal instanceof Source) {
        signal.update_count ??= new Cell(0);
        signal.update_count.get();
    }
    return signal.get();
}

/** @type {import('../validate/checks.js').Check} */
const count = (v) => (Number.isInteger(v) && Number(v) > 0 ? null : 'a whole number above 0');

/**
 * `set(value)` from inside an effect: a source fed from other signals copies them into its own,
 * which is no cycle, since nothing the effect reads depends on the source it sets.
 *
 * @param {any} value
 * @param {(value: any) => void} set
 */
function copy(value, set) {
    untracked(() => set(value));
}
