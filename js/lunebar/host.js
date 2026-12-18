// The JS half of the bridge (architecture.md, "The bridge"): the host functions Rust installed as
// `__host`, which config code never sees, and the callback table Rust reaches through one
// `dispatch(id, kind, payload)`. A host function that reports later is called through `request`,
// `open` or `subscribe`, the three conventions calls.rs speaks; only this file registers and
// forgets callbacks, and frees what they report on. Everything here is plain ES2023 plus the host
// object.

/**
 * @typedef {import('./host_functions.js').Host} Host
 * @typedef {import('./host_functions.js').Requests} Requests
 * @typedef {import('./host_functions.js').Openings} Openings
 * @typedef {import('./host_functions.js').Subscriptions} Subscriptions
 */

/**
 * The host functions, by name (host_functions.d.ts). Their arguments and results are plain values;
 * handles are numbers.
 *
 * @type {Host} Rust installed it, so only the declaration says what it is.
 */
export const host = /** @type {any} */ (globalThis).__host;
delete (/** @type {any} */ (globalThis).__host);

/**
 * Calls the host function `name` with `args`. tsc can't match a generic name to its arguments in a
 * spread call, so the callers check them against host_functions.d.ts and this takes them as is.
 *
 * @param {keyof Requests | keyof Openings | keyof Subscriptions} name
 * @param {unknown[]} args
 * @returns {unknown}
 */
function call(name, args) {
    const fn = /** @type {(...args: unknown[]) => unknown} */ (host[name]);
    return fn(...args);
}

/**
 * @typedef {import('./host_functions.js').Failure} Failure
 * @typedef {import('./host_functions.js').HandleId} HandleId
 * @typedef {import('./owner.js').Owner} Owner
 */
/**
 * @template T
 * @typedef {import('./host_functions.js').Answer<T>} Answer
 */
/**
 * A callback for one host function's reports: `kind` and `payload` as its `events` declare.
 *
 * @template {[string, unknown]} E
 * @typedef {(...event: E) => void} Callback
 */

/** @type {Map<number, (kind: string, payload: unknown) => void>} */
const callbacks = new Map();
let next_callback = 1;

host.set_dispatch((id, kind, payload) => callbacks.get(id)?.(kind, payload));

/**
 * Registers `fn` for Rust to call; returns its id, for a host function's callback argument.
 *
 * @template {[string, unknown]} E
 * @param {Callback<E>} fn
 * @returns {number}
 */
function callback(fn) {
    const id = next_callback++;
    // The host reports to a callback only what its host function declares.
    callbacks.set(id, /** @type {(kind: string, payload: unknown) => void} */ (fn));
    return id;
}

/**
 * The value JSON text from the host holds.
 *
 * @template T
 * @param {import('./host_functions.js').JsonText<T>} text
 * @returns {T}
 */
export function parse_json(text) {
    // It's a string the host declared as JSON text of a `T`.
    return JSON.parse(/** @type {string} */ (/** @type {unknown} */ (text)));
}

/** How many callbacks are registered, for leak tests. */
export function callback_count() {
    return callbacks.size;
}

/** The rejection of work cancelled because its owner was disposed; never logged. */
export class AbortError extends Error {
    /** A short text to show (api.md, "Errors"). */
    reason = 'Cancelled';

    constructor(message = 'aborted: its owner was disposed') {
        super(message);
        this.name = 'AbortError';
    }
}

/** A `pick` program that failed to compile or run (pick.js). */
export class PickError extends Error {
    /** @param {string} message */
    constructor(message) {
        super(message);
        this.name = 'PickError';
        /** A short text to show (api.md, "Errors"). */
        this.reason = 'Unexpected data';
    }
}

/** @type {Record<string, new (message: string) => Error>} */
const ERRORS = { AbortError, PickError, TypeError };

/**
 * The Error a failed host call rejects with, of the class its `name` says (a plain `Error` for a
 * name without one), with the host's `reason`.
 *
 * @param {Failure} failure
 * @returns {Error & { reason: string }}
 */
export function host_error({ name, message, reason }) {
    const Class = Object.hasOwn(ERRORS, name) ? ERRORS[name] : Error;
    return Object.assign(new Class(message), { reason });
}

/**
 * Something the host holds for JS (a stream, a proxy, a timer), and the callback its reports
 * arrive on. Closed with its owner, or by `close()`; when it reports `ended`, the host has let it
 * go already.
 *
 * @template {[string, unknown]} [E=[string, unknown]]
 */
export class HostHandle {
    /** The host's handle; 0 until it's open. */
    id = 0;
    #callback = 0;
    #drop_cleanup = () => {};

    /**
     * @param {Owner | null} owner it's closed with; none for a global's
     * @param {Callback<E>} on_event
     * @param {(callback: number) => number} start asks the host, given the callback's id; the
     *   handle, or 0 until it's open
     */
    constructor(owner, on_event, start) {
        this.#callback = callback(
            /** @type {Callback<E>} */ (
                (...event) => {
                    if (event[0] === 'ended') this.#forget();
                    on_event(...event);
                }
            ),
        );
        if (owner) this.#drop_cleanup = owner.on_cleanup(() => this.close());
        try {
            this.id = start(this.#callback);
        } catch (e) {
            this.close();
            throw e;
        }
    }

    /** Whether it still reports: not closed and not ended. */
    get open() {
        return this.#callback !== 0;
    }

    /** Stops it: the host frees what it holds, and nothing more is reported. */
    close() {
        if (!this.open) return;
        if (this.id) host.free(this.id);
        this.#forget();
    }

    #forget() {
        this.#drop_cleanup();
        callbacks.delete(this.#callback);
        this.#callback = 0;
    }
}

/**
 * Calls a request: `name(...args, token, callback)`, answered once. The Promise resolves with the
 * `ok` payload or rejects with the `err` as `host_error`, and rejects with an AbortError as soon as
 * `owner` goes (whose token then cancels the host's side).
 *
 * @template {keyof Requests} N
 * @param {Owner} owner
 * @param {N} name
 * @param {Requests[N]['args']} args
 * @returns {Promise<Requests[N]['result']>}
 */
export function request(owner, name, ...args) {
    if (owner.disposed) return Promise.reject(new AbortError());
    return new Promise((resolve, reject) => {
        const drop = owner.on_cleanup(() => {
            callbacks.delete(id);
            reject(new AbortError());
        });
        /** @type {Callback<Answer<Requests[N]['result']>>} */
        const on_answer = (kind, payload) => {
            drop();
            callbacks.delete(id);
            if (kind === 'ok') resolve(payload);
            else reject(host_error(payload));
        };
        const id = callback(on_answer);
        try {
            call(name, [...args, owner.token, id]);
        } catch (e) {
            drop();
            callbacks.delete(id);
            reject(e);
        }
    });
}

/**
 * Calls an opening: `name(...args, token, callback)`. Resolves with its handle once it's open, or
 * rejects as a request does; its reports go to `on_event`, from before it's open until it's closed
 * (with `owner`, at the latest).
 *
 * @template {keyof Openings} N
 * @param {Owner} owner
 * @param {N} name
 * @param {Openings[N]['args']} args
 * @param {Callback<Openings[N]['events']>} on_event
 * @returns {Promise<HostHandle>}
 */
export function open(owner, name, args, on_event) {
    if (owner.disposed) return Promise.reject(new AbortError());
    return new Promise((resolve, reject) => {
        const drop = owner.on_cleanup(() => reject(new AbortError()));
        /** @type {Callback<Answer<HandleId> | Openings[N]['events']>} */
        const on_report = (...report) => {
            if (report[0] === 'ok') {
                drop();
                handle.id = report[1];
                resolve(handle);
            } else if (report[0] === 'err') {
                drop();
                handle.close();
                reject(host_error(report[1]));
            } else on_event(...report);
        };
        /** @type {HostHandle} */
        let handle;
        try {
            handle = new HostHandle(owner, on_report, (id) => {
                call(name, [...args, owner.token, id]);
                return 0;
            });
        } catch (e) {
            drop();
            throw e;
        }
    });
}

/**
 * Calls a subscription: `name(...args, callback)` gives its handle at once, and its reports go to
 * `on_event` until it's closed (with `owner`, at the latest) or ends.
 *
 * @template {keyof Subscriptions} N
 * @param {Owner | null} owner none for a global's
 * @param {N} name
 * @param {Subscriptions[N]['args']} args
 * @param {Callback<Subscriptions[N]['events']>} on_event
 * @returns {HostHandle}
 */
export function subscribe(owner, name, args, on_event) {
    // A subscription returns its handle (host_functions.d.ts); `place_bars` returns none.
    return new HostHandle(
        owner,
        on_event,
        (id) => /** @type {number} */ (call(name, [...args, id])) || 0,
    );
}

/** @type {Map<number, HostHandle>} timer handle -> its timer */
const timers = new Map();

/**
 * Calls `fn` once after `ms` milliseconds, on the main loop.
 *
 * @param {(...args: any[]) => void} fn
 * @param {number} [ms]
 * @param {...any} args
 * @returns {number}
 */
function set_timeout(fn, ms = 0, ...args) {
    const timer = subscribe(null, 'timeout', [Math.max(0, Number(ms) || 0)], () => {
        timers.delete(timer.id);
        fn(...args);
    });
    timers.set(timer.id, timer);
    return timer.id;
}

/** @param {number | undefined} handle */
function clear_timeout(handle) {
    if (handle === undefined) return;
    timers.get(handle)?.close();
    timers.delete(handle);
}

/** @type {Map<number, number>} interval id -> its current timer handle */
const intervals = new Map();
let next_interval = 1;

/**
 * Calls `fn` every `ms` milliseconds until `clearInterval`.
 *
 * @param {(...args: any[]) => void} fn
 * @param {number} [ms]
 * @param {...any} args
 * @returns {number}
 */
function set_interval(fn, ms = 0, ...args) {
    const interval = next_interval++;
    const schedule = () => {
        intervals.set(
            interval,
            set_timeout(() => {
                schedule();
                fn(...args);
            }, ms),
        );
    };
    schedule();
    return interval;
}

/** @param {number | undefined} interval */
function clear_interval(interval) {
    if (interval === undefined) return;
    clear_timeout(intervals.get(interval));
    intervals.delete(interval);
}

Object.assign(globalThis, {
    setTimeout: set_timeout,
    clearTimeout: clear_timeout,
    setInterval: set_interval,
    clearInterval: clear_interval,
});
