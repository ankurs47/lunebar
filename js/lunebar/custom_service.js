// `bar.service(name, setup)` (services.md, "Custom services"): a service written in JS with the
// built-ins' lifecycle. `setup` runs once, under an owner that lives for the runtime, and only
// declares: a feed's work starts while one of its signals is read, and stops `linger` after the
// last reader goes. What the service logs is filed under its name.
import { argument, argument_error, check_options } from './arguments.js';
import { callback, duration, string } from './checks.js';
import { Owner, root } from './owner.js';
import { PENDING, State } from './signal.js';
import { family, Source } from './source.js';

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
 * A signal of one feed, made by `feed.state(init)`: pending until the feed's `ready()`, which
 * gives it `init` if the feed hasn't set it by then. Reading it counts as reading the feed.
 *
 * @template [T=any]
 * @extends {State<T>}
 */
class FeedState extends State {
    /**
     * @param {T} init
     * @param {Feed} feed
     */
    constructor(init, feed) {
        super(/** @type {T} */ (/** @type {unknown} */ (PENDING)));
        this.init = init;
        feed.states.push(this);
        this.feed = feed;
    }

    get() {
        this.feed.source.readers.read();
        return super.get();
    }

    /** Ends the pending, if nothing has been set. */
    settle() {
        if (this.value === PENDING) this.write(this.init);
    }
}

/** What `feed(name, start)` returns: the work, and the signals it fills. */
class Feed {
    /** @type {FeedState[]} */
    states = [];
    /** @type {Source<boolean>} the feed's lifecycle: running while any of its signals is read */
    source;

    /**
     * @param {string} service
     * @param {string} name
     * @param {(feed: { ready: () => void }) => unknown} start
     * @param {number | string} linger
     */
    constructor(service, name, start, linger) {
        this.service = service;
        this.name = name;
        made.get(service)?.push(this);
        this.source = new Source({
            linger,
            start: () => start({ ready: this.ready }),
        });
    }

    /** `running`, `lingering` with no reader left, or `stopped`. */
    get status() {
        if (!this.source.running) return 'stopped';
        return this.source.readers.count === 0 ? 'lingering' : 'running';
    }

    /** The feed's first values are in: what it hasn't set takes its initial value. */
    ready = () => {
        for (const state of this.states) state.settle();
        this.source.set(true);
    };

    /**
     * A signal the feed fills: `start` sets it, readers keep the feed running.
     *
     * @template T
     * @param {T} init its value once `ready()` is called without it being set
     * @returns {State<T>}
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
        await this.source.ready();
    }
}

/**
 * `feed(name, start, { linger })` of a service.
 *
 * @param {string} service
 * @param {string} name
 * @param {(feed: { ready: () => void }) => unknown} start
 * @param {{ linger?: number | string }} [opts]
 * @returns {Feed}
 */
function feed(service, name, start, opts = {}) {
    const api = 'feed';
    argument(api, string, name, 'name');
    argument(api, callback, start, 'start');
    const { linger = LINGER_S } = check_options(api, { linger: duration }, opts);
    return new Feed(service, name, start, linger);
}

/**
 * `bar.service(name, setup)`: the service `setup` returns, plus `available`.
 *
 * @template {Record<string, unknown>} T
 * @param {string} name unique, `snake_case`
 * @param {(tools: { available: State<boolean>, feed: (name: string, start: (feed: { ready: () => void }) => unknown, opts?: { linger?: number | string }) => Feed, family: typeof family }) => T} setup
 * @returns {Readonly<T & { available: State<boolean> }>}
 */
export function service(name, setup) {
    argument('bar.service', callback, setup, 'setup');
    check_name(name);
    made.set(name, []);
    const available = new State(true);
    const owner = new Owner(root, name);
    const tools = {
        available,
        feed: (/** @type {string} */ n, /** @type {any} */ start, /** @type {any} */ opts) =>
            feed(name, n, start, opts),
        family,
    };
    const declared = owner.run(() => setup(tools));
    if (declared === null || typeof declared !== 'object' || 'available' in declared) {
        throw argument_error(
            'bar.service',
            "setup returns an object of the service's fields, without an 'available'",
        );
    }
    return Object.freeze({ ...declared, available });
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
 * @returns {{ name: string, subscribers: null, feeds: { name: string, state: string, readers: number }[] }[]}
 */
export function describe_services() {
    return [...made].map(([name, feeds]) => ({
        name,
        subscribers: null,
        feeds: feeds.map((f) => ({
            name: f.name,
            state: f.status,
            readers: f.source.readers.count,
        })),
    }));
}
