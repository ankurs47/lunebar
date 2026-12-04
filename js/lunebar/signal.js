// Signals and the dependency graph (api.md, "Reactivity"). A computation (a derive or an effect)
// subscribes to what it reads with `get`. Sets change values at once and notify subscribers: a
// derive only marks itself stale, an effect queues itself for the next flush (effect.js). Derives
// are pulled: reading one brings it up to date first, so nothing sees a mix of old and new values.
// A derive with no subscribers subscribes to nothing, so an unread one never keeps a source (and
// so a service's feed) running; it checks its sources' versions when read instead.
import { report } from './report.js';

/**
 * What subscribes to signals: a derive or an effect.
 *
 * @typedef {object} Computation
 * @property {Map<Signal, number>} sources what the last run read, with the version it saw
 * @property {Set<Signal>} subscriptions what it is subscribed to
 * @property {boolean} subscribed whether it subscribes to what it reads
 * @property {boolean} pure whether setting signals in it is an error (derives, properties)
 * @property {() => void} notify called when a source may have changed
 */

/** @type {Computation | null} the computation running now, which `get` subscribes */
let observer = null;
/** Bumped by every change, so an unsubscribed derive knows when to check its sources. */
let epoch = 0;

/**
 * @template T
 * @typedef {false | ((a: T, b: T) => boolean)} Equals
 */

export class Signal {
    /** @type {any} */
    value = null;
    version = 0;
    /** @type {Set<Computation>} */
    observers = new Set();

    /** The current value; subscribes the running computation. */
    get() {
        if (observer?.subscribed && !observer.subscriptions.has(this)) {
            observer.subscriptions.add(this);
            this.subscribe(observer);
        }
        const value = this.peek();
        observer?.sources.set(this, this.version);
        return value;
    }

    /** The current value, without subscribing. */
    peek() {
        this.bring_up_to_date();
        return this.value;
    }

    /**
     * A signal of `fn(value)`: `bar.derive(() => fn(s.get()))`.
     *
     * @param {(value: any) => any} fn
     */
    map(fn) {
        return new Derive(() => fn(this.get()));
    }

    /** Resolves with a fresh value; plain signals always have one. */
    ready() {
        return Promise.resolve(this.peek());
    }

    /** Brings the value up to date; only derives can be behind. */
    bring_up_to_date() {}

    /** @param {Computation} computation */
    subscribe(computation) {
        if (this.observers.size === 0) this.observed();
        this.observers.add(computation);
    }

    /** @param {Computation} computation */
    unsubscribe(computation) {
        this.observers.delete(computation);
        if (this.observers.size === 0) this.unobserved();
    }

    /** The first subscriber came. */
    observed() {}

    /** The last subscriber went. */
    unobserved() {}

    /**
     * Sets the value and notifies subscribers, unless it equals the old one.
     *
     * @param {any} value
     * @param {Equals<any>} equals
     */
    write(value, equals) {
        if (observer?.pure) {
            throw new Error("a signal can't be set inside a derive or property; use bar.effect");
        }
        if (equals !== false && equals(this.value, value)) return;
        this.value = value;
        this.version++;
        epoch++;
        for (const o of [...this.observers]) o.notify();
    }
}

/** A writable signal: `bar.state(init, { equals })`. */
export class State extends Signal {
    /**
     * @param {any} init
     * @param {{ equals?: Equals<any> }} [opts]
     */
    constructor(init, { equals = Object.is } = {}) {
        super();
        this.value = init;
        this.equals = equals;
    }

    /** @param {any} value */
    set(value) {
        this.write(value, this.equals);
    }

    /** @param {(value: any) => any} fn */
    update(fn) {
        this.set(fn(this.peek()));
    }
}

/** A read-only signal computed from others, cached: `bar.derive(fn, { equals })`. */
export class Derive extends Signal {
    /** @type {Map<Signal, number>} */
    sources = new Map();
    /** @type {Set<Signal>} */
    subscriptions = new Set();
    subscribed = false;
    pure = true;
    computed = false;
    /** Whether a source changed since the last check, while subscribed. */
    stale = true;
    /** The epoch of the last check, while unsubscribed. */
    checked = -1;

    /**
     * @param {() => any} fn
     * @param {{ equals?: Equals<any> }} [opts]
     */
    constructor(fn, { equals = Object.is } = {}) {
        super();
        this.fn = fn;
        this.equals = equals;
    }

    bring_up_to_date() {
        if (this.subscribed ? !this.stale : this.checked === epoch) return;
        this.stale = false;
        this.checked = epoch;
        if (!this.computed || sources_changed(this)) this.compute();
    }

    /** Runs `fn`; a throw or a Promise keeps the last result. */
    compute() {
        let value;
        try {
            value = track(this, this.fn);
        } catch (e) {
            report(e, 'a derive');
            return;
        }
        if (is_thenable(value)) {
            report(
                new Error('a derive returned a Promise: use bar.effect or bar.poll'),
                'a derive',
            );
            return;
        }
        this.computed = true;
        if (this.equals !== false && this.equals(this.value, value)) return;
        this.value = value;
        this.version++;
    }

    notify() {
        if (this.stale) return;
        this.stale = true;
        for (const o of [...this.observers]) o.notify();
    }

    // Recomputed on subscribing, so what it reads is subscribed (and sources started) first.
    observed() {
        this.subscribed = true;
        this.stale = false;
        this.compute();
    }

    unobserved() {
        this.subscribed = false;
        this.checked = -1;
        unsubscribe_all(this);
    }
}

/**
 * Runs `fn` as `computation`'s run: what it reads becomes the computation's sources, and
 * subscriptions to what it no longer reads are dropped.
 *
 * @template T
 * @param {Computation} computation
 * @param {() => T} fn
 * @returns {T}
 */
export function track(computation, fn) {
    const previous = observer;
    observer = computation;
    computation.sources = new Map();
    try {
        return fn();
    } finally {
        observer = previous;
        for (const s of computation.subscriptions) {
            if (!computation.sources.has(s)) {
                computation.subscriptions.delete(s);
                s.unsubscribe(computation);
            }
        }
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
    const previous = observer;
    observer = null;
    try {
        return fn();
    } finally {
        observer = previous;
    }
}

/**
 * Whether any source of `computation` has a newer version than it last saw, bringing derives up
 * to date on the way.
 *
 * @param {Computation} computation
 */
export function sources_changed(computation) {
    for (const [source, version] of computation.sources) {
        source.bring_up_to_date();
        if (source.version !== version) return true;
    }
    return false;
}

/** @param {Computation} computation */
export function unsubscribe_all(computation) {
    for (const s of computation.subscriptions) s.unsubscribe(computation);
    computation.subscriptions.clear();
}

/**
 * @param {unknown} value
 * @returns {value is PromiseLike<unknown>}
 */
export function is_thenable(value) {
    return typeof (/** @type {any} */ (value)?.then) === 'function';
}
