// `bar.service(name, setup)` (services.md, "Custom services"): a service written in JS with the
// built-ins' lifecycle. `setup` runs once, under an owner that lives for the runtime, and only
// declares: a feed's work starts while one of its signals is read, and stops `linger` after the
// last reader goes. What the service logs is filed under its name.
import { argument, argument_error, check_options } from './arguments.js';
import { callback, duration, string } from './checks.js';
import { is_plain_object } from './config.js';
import { current_owner, Owner, root } from './owner.js';
import { last_service_error } from './service_errors.js';
import { PENDING, read_only, State } from './signal.js';
import { families, family, Source } from './source.js';

/** How long a feed runs after its last reader goes, as a built-in's does (services.md). */
const LINGER_S = 10;

/** Names a service can't take: the log's other sources (diagnostics.md). */
const RESERVED = new Set(['core', 'config']);

/**
 * The services made so far, by name, with their feeds, for `lunebar msg services`.
 *
 * @type {Map<string, Feed[]>}
 */
const made = new Map();

/**
 * The `options` signal of each custom service, which `services.<name>` of the config sets.
 *
 * @type {Map<string, State<Record<string, unknown>>>}
 */
const options_of = new Map();

/**
 * Hands the custom service `name`, if there is one, its `services.<name>` from the config.
 *
 * @param {string} name
 * @param {unknown} options
 * @returns {boolean} whether `name` is a custom service
 */
export function configure_custom_service(name, options) {
    const signal = options_of.get(name);
    if (!signal) return false;
    if (!is_plain_object(options))
        throw new Error(`services.${name}: expected an object of options`);
    signal.set(options);
    return true;
}

/**
 * A signal of one feed, made by `feed.state(init)`: pending until the feed's `ready()`, which
 * gives it `init` if the feed hasn't set it by then. Reading it counts as reading the feed.
 *
 * @template [T=any]
 * @extends {State<T>}
 */
class FeedState extends State {
    // Private, so the generated types keep FeedState distinct from State (ReadOnlyFeedStates).
    #init;
    #feed;

    /**
     * @internal
     * @param {T} init
     * @param {Feed} feed
     */
    constructor(init, feed) {
        super(/** @type {T} */ (/** @type {unknown} */ (PENDING)));
        this.#init = init;
        this.#feed = feed;
        feed.states.push(this);
    }

    get() {
        if (!this.#feed.source.readers.read()) this.#feed.touch();
        return super.get();
    }

    peek() {
        this.#feed.touch();
        return super.peek();
    }

    // Not through `peek`: a feed updating its own signal (a message arriving) must not count as a
    // read, or it would hold itself running.
    /** @param {(value: T) => T} fn */
    update(fn) {
        this.set(fn(super.peek()));
    }

    toggle() {
        this.set(/** @type {T} */ (!super.peek()));
    }

    /** @internal Ends the pending, if nothing has been set. */
    settle() {
        super.settle(this.#init);
    }
}

/** What `feed(name, start)` returns: the work, and the signals it fills. */
class Feed {
    /** @internal @type {FeedState[]} */
    states = [];
    /** @internal @type {Source<boolean>} running while any of the feed's signals is read */
    source;
    /** @internal @type {string} */
    name;

    /**
     * @internal
     * @param {string} name
     * @param {(feed: { ready: () => void }) => unknown} start
     * @param {number | string} linger
     */
    constructor(name, start, linger) {
        this.name = name;
        this.source = new Source({ linger, start: () => start({ ready: this.#ready_for_run() }) });
    }

    /**
     * @internal Runs the feed for one linger period, as a built-in's `.peek()` does; asked in a
     * microtask, since the feed may set signals as it starts, which the reader can't take.
     */
    touch() {
        if (this.#touching) return;
        this.#touching = true;
        queueMicrotask(() => {
            this.use().then(
                () => (this.#touching = false),
                // Never ready within the wait: the feed's own problem, logged by it.
                () => (this.#touching = false),
            );
        });
    }

    #touching = false;

    /** @internal `running`, `lingering` with no reader left, or `stopped`. */
    get status() {
        if (!this.source.running) return 'stopped';
        return this.source.readers.count === 0 ? 'lingering' : 'running';
    }

    /**
     * The `ready` of the run starting now: once the run is over, a late call does nothing, so it
     * can't make the next run look fresh.
     *
     * @returns {() => void}
     */
    #ready_for_run() {
        const run = current_owner();
        return () => {
            if (run.disposed) return;
            for (const state of this.states) state.settle();
            this.source.set(true);
        };
    }

    /**
     * A signal the feed fills: `start` sets it, readers keep the feed running.
     *
     * @template T
     * @param {T} init its value once `ready()` is called without it being set
     * @returns {FeedState<T>}
     */
    state(init) {
        return new FeedState(init, this);
    }

    /**
     * Runs the feed for one linger period, resolving at its `ready()`: for a method that needs
     * the connection.
     *
     * @returns {Promise<void>}
     */
    async use() {
        // Held until it is ready, so a feed near the end of its linger isn't stopped under the
        // method; releasing it starts a full linger.
        const release = this.source.readers.add();
        try {
            await this.source.ready();
        } finally {
            release();
        }
    }
}

/**
 * `feed(name, start, { linger })` of a service.
 *
 * @param {Feed[]} feeds the service's, which this one joins
 * @param {string} name
 * @param {(feed: { ready: () => void }) => unknown} start
 * @param {{ linger?: number | string }} [opts]
 * @returns {Feed}
 */
function feed(feeds, name, start, opts = {}) {
    const api = 'feed';
    argument(api, string, name, 'name');
    argument(api, callback, start, 'start');
    const { linger = LINGER_S } = check_options(api, { linger: duration }, opts);
    const made_feed = new Feed(name, start, linger);
    feeds.push(made_feed);
    return made_feed;
}

/**
 * `T` with each `feed.state` field a read-only signal, as readers see it.
 *
 * @template T
 * @typedef {{ [K in keyof T]: T[K] extends FeedState<infer U> ? import('./signal.js').Signal<U> : T[K] }} ReadOnlyFeedStates
 */

/**
 * `bar.service(name, setup)`: the service `setup` returns, plus `available`.
 *
 * @template {Record<string, unknown>} T
 * @param {string} name unique, `snake_case`
 * @param {(tools: { available: State<boolean>, options: import('./signal.js').Signal<Record<string, unknown>>, feed: (name: string, start: (feed: { ready: () => void }) => unknown, opts?: { linger?: number | string }) => Feed, family: typeof family }) => T} setup
 * `options` holds the config's `services.<name>`, `{}` until it's loaded
 * @returns {Readonly<ReadOnlyFeedStates<T> & { available: State<boolean> }>}
 */
export function service(name, setup) {
    check_name(name);
    argument('bar.service', callback, setup, 'setup');
    const available = new State(true);
    /** @type {State<Record<string, unknown>>} */
    const options = new State({});
    const owner = new Owner(root, name);
    /** @type {Feed[]} */
    const feeds = [];
    const tools = {
        available,
        options: read_only(options),
        feed: (/** @type {string} */ n, /** @type {any} */ start, /** @type {any} */ opts) =>
            feed(feeds, n, start, opts),
        family,
    };
    try {
        const declared = owner.run(() => setup(tools));
        if (!is_plain_object(declared) || 'available' in declared) {
            throw argument_error(
                'bar.service',
                "setup returns an object of the service's fields, without an 'available'",
            );
        }
        // Named only now: a setup that failed leaves the name free for the fix on reload.
        made.set(name, feeds);
        options_of.set(name, options);
        // gated() swaps each FeedState for its read-only view, which the return type states.
        return /** @type {any} */ (
            Object.freeze({ ...gated(name, declared, available), available })
        );
    } catch (e) {
        owner.dispose();
        throw e;
    }
}

/**
 * `fields` with each feed state shown read-only (the feed sets it, not a reader) and each method wrapped to throw `<name>: unavailable` while `available` is false, as
 * a built-in's do (a family reads signals, so it is left). The wrapper only checks: the method runs, and logs, under its caller's owner.
 *
 * @template {Record<string, unknown>} T
 * @param {string} name
 * @param {T} fields
 * @param {State<boolean>} available
 * @returns {T}
 */
function gated(name, fields, available) {
    const entries = Object.entries(fields).map(([key, value]) => {
        if (value instanceof FeedState) return [key, read_only(value)];
        if (typeof value !== 'function' || families.has(value)) return [key, value];
        // An `async` method rejects, as a built-in's does; any other throws, since a function
        // that returns a Promise can't be told apart before it is called.
        const rejects = value.constructor.name === 'AsyncFunction';
        return [
            key,
            (/** @type {unknown[]} */ ...args) => {
                if (!available.peek()) {
                    const error = new Error(`${name}: unavailable`);
                    if (rejects) return Promise.reject(error);
                    throw error;
                }
                return value(...args);
            },
        ];
    });
    return /** @type {T} */ (Object.fromEntries(entries));
}

/** @param {string} name */
function check_name(name) {
    argument('bar.service', string, name, 'name');
    if (!/^[a-z][a-z0-9]*(_[a-z0-9]+)*$/.test(name)) {
        throw argument_error('bar.service', `'${name}' isn't snake_case`);
    }
    if (RESERVED.has(name) || made.has(name)) {
        throw argument_error('bar.service', `a service called '${name}' exists`);
    }
}

/**
 * Each custom service with its feeds' states, as the host's `services` command lists the
 * built-ins'.
 *
 * @returns {{ name: string, subscribers: null, last_error: import('./service_errors.js').ServiceError | null,
 *   feeds: { name: string, state: string, readers: number }[] }[]}
 */
export function describe_services() {
    return [...made].map(([name, feeds]) => ({
        name,
        subscribers: null,
        last_error: last_service_error(name),
        feeds: feeds.map((f) => ({
            name: f.name,
            state: f.status,
            readers: f.source.readers.count,
        })),
    }));
}
