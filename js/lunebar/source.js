// Signals fed by work that runs only while something reads them (api.md, "Reactivity"):
// `bar.source`, and `bar.family` and `bar.history` built on it. Stopped, a source keeps its last
// value. A service's feeds (#102) are sources of several signals, built on the same idea.
import { effect } from './effect.js';
import { current_owner, Owner } from './owner.js';
import { Signal, untracked } from './signal.js';
import { call } from './task.js';
import { seconds } from './time.js';

// How long `ready()` waits for a stopped source's first value (api.md).
const READY_TIMEOUT_S = 5;

/**
 * @typedef {object} SourceOptions
 * @property {any} [init] the value before the first `set`; `null` by default
 * @property {(set: (value: any) => void) => unknown} start runs under the source's own owner
 *   while anything subscribes; may be a generator
 * @property {number | string} [linger] how long it keeps running after the last subscriber goes
 * @property {() => void} [on_stop] called when it stops, for `family`
 */

/** A read-only signal whose `start(set)` runs while anything subscribes: `bar.source(opts)`. */
export class Source extends Signal {
    /** @type {Owner | null} the running start's owner */
    running = null;
    /** Whether a value was set since it started. */
    fresh = false;
    linger_timer = 0;

    /** @param {SourceOptions} opts */
    constructor({ init = null, start, linger = 0, on_stop }) {
        super();
        this.value = init;
        this.start = start;
        this.linger = seconds(linger);
        this.on_stop = on_stop;
        this.parent = current_owner();
    }

    /** @param {any} value */
    set = (value) => {
        this.fresh = true;
        this.write(value, Object.is);
    };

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
        untracked(() => call(running, 'a source', this.start, this.set));
    }

    unobserved() {
        if (this.linger === 0) this.stop();
        else this.linger_timer = setTimeout(() => this.stop(), this.linger * 1000);
    }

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
        return new Promise((resolve, reject) => {
            const waiter = new Waiter(this, resolve, reject);
            this.subscribe(waiter);
            if (this.fresh) waiter.notify();
        });
    }
}

/** A subscriber that keeps a source running until its next value, for `ready()`. */
class Waiter {
    /**
     * @param {Source} source
     * @param {(value: any) => void} resolve
     * @param {(error: Error) => void} reject
     */
    constructor(source, resolve, reject) {
        this.source = source;
        this.resolve = resolve;
        this.timer = setTimeout(() => {
            this.release();
            reject(new Error(`no value within ${READY_TIMEOUT_S} s`));
        }, READY_TIMEOUT_S * 1000);
    }

    notify() {
        clearTimeout(this.timer);
        this.release();
        this.resolve(this.source.value);
    }

    release() {
        this.source.unsubscribe(this);
    }
}

/**
 * `bar.source(start, { init, linger })`.
 *
 * @param {SourceOptions['start']} start
 * @param {{ init?: any, linger?: number | string }} [opts]
 */
export function source(start, opts = {}) {
    return new Source({ ...opts, start });
}

/**
 * `bar.family(make, { linger })`: a function of a key that returns one shared signal per key. The
 * first read of a key's signal runs `make(...key)` under the owner `family` was called in; the
 * signal is forgotten `linger` after its last subscriber goes.
 *
 * @param {(...key: any[]) => Signal} make
 * @param {{ linger?: number | string }} [opts]
 */
export function family(make, { linger = 0 } = {}) {
    const owner = current_owner();
    /** @type {Map<string, Source>} */
    const signals = new Map();
    return (/** @type {any[]} */ ...key) => {
        const id = JSON.stringify(key);
        let signal = signals.get(id);
        if (!signal) {
            signal = owner.run(() => keyed(make, key, linger, () => signals.delete(id)));
            signals.set(id, signal);
        }
        return signal;
    };
}

/**
 * @param {(...key: any[]) => Signal} make
 * @param {any[]} key
 * @param {number | string} linger
 * @param {() => void} forget
 */
function keyed(make, key, linger, forget) {
    const start = (/** @type {(value: any) => void} */ set) => {
        const made = make(...key);
        effect(() => set(made.get()));
    };
    return new Source({ start, linger, on_stop: forget });
}

/**
 * `bar.history(signal, n)`: a signal of the last `n` values of `signal`, oldest first, gathered
 * while it is read.
 *
 * @param {Signal} signal
 * @param {number} n
 */
export function history(signal, n) {
    const values = new Source({
        init: [],
        start: (set) => effect(() => set([...values.peek(), signal.get()].slice(-n))),
    });
    return values;
}
