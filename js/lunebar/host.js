// The JS half of the bridge (architecture.md, "The bridge"): the host functions Rust installed as
// `__host`, which config code never sees, and the callback table Rust reaches through one
// `dispatch(id, kind, payload)`. Everything here is plain ES2023 plus the host object.

/**
 * The host functions, by name. Their arguments and results are plain values; handles are numbers.
 *
 * @type {Record<string, (...args: any[]) => any>}
 */
export const host = /** @type {any} */ (globalThis).__host;
delete (/** @type {any} */ (globalThis).__host);

/** @typedef {(kind: string, payload: any) => void} Callback */

/** @type {Map<number, Callback>} */
const callbacks = new Map();
let next_callback = 1;

host.set_dispatch(
    /** @type {(id: number, kind: string, payload: unknown) => void} */
    (id, kind, payload) => callbacks.get(id)?.(kind, payload),
);

/**
 * Registers `fn` for Rust to call; returns its id, for a host function's callback argument.
 *
 * @param {Callback} fn
 * @returns {number}
 */
export function callback(fn) {
    const id = next_callback++;
    callbacks.set(id, fn);
    return id;
}

/**
 * Registers `fn` for one call: it's forgotten as it runs. For a timer, an idle or a call's answer.
 *
 * @param {Callback} fn
 * @returns {number}
 */
export function once(fn) {
    const id = callback((kind, payload) => {
        forget(id);
        fn(kind, payload);
    });
    return id;
}

/**
 * Forgets a callback: Rust calls to it are dropped from now on.
 *
 * @param {number} id
 */
export function forget(id) {
    callbacks.delete(id);
}

/**
 * Registers `fn` and hands its id to `register`, which asks the host and returns the handle; until
 * `owner` goes, then frees the handle and forgets `fn`. Returns a function that does that sooner.
 *
 * @param {import('./owner.js').Owner} owner
 * @param {(id: number) => number} register
 * @param {Callback} fn
 * @returns {() => void}
 */
export function subscribe(owner, register, fn) {
    const id = callback(fn);
    let handle;
    try {
        handle = register(id);
    } catch (e) {
        forget(id);
        throw e;
    }
    let open = true;
    const off = () => {
        if (!open) return;
        open = false;
        host.free(handle);
        forget(id);
    };
    const drop_cleanup = owner.on_cleanup(off);
    return () => {
        drop_cleanup();
        off();
    };
}

/**
 * A callback for something the host opens and then reports on: `ok` goes to `opened`, `err` to
 * `failed` as a `host_error` (forgotten then, as nothing follows), any other kind to `on_event`.
 *
 * @param {(payload: any) => void} opened
 * @param {(e: Error) => void} failed
 * @param {Callback} on_event
 * @returns {number}
 */
export function opening(opened, failed, on_event) {
    const id = callback((kind, payload) => {
        if (kind === 'ok') opened(payload);
        else if (kind === 'err') {
            forget(id);
            failed(host_error(payload));
        } else on_event(kind, payload);
    });
    return id;
}

/** How many callbacks are registered, for leak tests. */
export function callback_count() {
    return callbacks.size;
}

/**
 * Calls a host function that waits: its last argument is a callback id, answered once with `ok`
 * (the Promise resolves with the payload) or `err` (it rejects with `host_error`).
 *
 * @param {string} name
 * @param {...unknown} args the arguments before the callback
 * @returns {Promise<any>}
 */
export function call(name, ...args) {
    return new Promise((resolve, reject) => {
        const id = once((kind, payload) => {
            if (kind === 'ok') resolve(payload);
            else reject(host_error(payload));
        });
        try {
            host[name](...args, id);
        } catch (e) {
            forget(id);
            reject(e);
        }
    });
}

/** The rejection of work cancelled because its owner was disposed; never logged. */
export class AbortError extends Error {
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
    }
}

/** @type {Record<string, new (message: string) => Error>} */
const ERRORS = { AbortError, PickError, TypeError };

/**
 * The Error a failed host call rejects with, of the class its `name` says; a plain `Error` for a
 * name without one.
 *
 * @param {{ name: string, message: string }} failure
 * @returns {Error}
 */
export function host_error({ name, message }) {
    const Class = Object.hasOwn(ERRORS, name) ? ERRORS[name] : Error;
    return new Class(message);
}

/** @type {Map<number, number>} timer handle -> callback id */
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
    const id = once(() => {
        timers.delete(handle);
        fn(...args);
    });
    const handle = /** @type {number} */ (host.timeout(Math.max(0, Number(ms) || 0), id));
    timers.set(handle, id);
    return handle;
}

/** @param {number | undefined} handle */
function clear_timeout(handle) {
    if (handle === undefined) return;
    const id = timers.get(handle);
    if (id === undefined) return;
    timers.delete(handle);
    forget(id);
    host.free(handle);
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
