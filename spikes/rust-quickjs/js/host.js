// The JS half of the handle bridge, plus a minimal owner tree: enough of Lunebar's shape to test.
import { effect, signal } from './alien-signals/index.mjs';

export { signal };
const host = globalThis.__host;
const callbacks = new Map();
let next_callback = 1;

host.set_dispatch((id, kind, payload) => callbacks.get(id)?.(kind, payload));

export function register(fn) {
    const id = next_callback++;
    callbacks.set(id, fn);
    return id;
}

export function unregister(id) {
    callbacks.delete(id);
}

/** Live handles on both sides, for leak checks. */
export function live() {
    return { callbacks: callbacks.size, ...host.counts() };
}

/** @type {Owner | null} */
export let current = null;

/** Sets the current owner and returns the previous one (for the promise-hook probe). */
export function swap_owner(owner) {
    const prev = current;
    current = owner;
    return prev;
}

export class Owner {
    cleanups = [];
    disposed = false;

    constructor(parent = current) {
        parent?.on_dispose(() => this.dispose());
    }

    run(fn) {
        const prev = current;
        current = this;
        try {
            return fn();
        } finally {
            current = prev;
        }
    }

    on_dispose(fn) {
        if (this.disposed) fn();
        else this.cleanups.push(fn);
    }

    dispose() {
        if (this.disposed) return;
        this.disposed = true;
        for (const fn of this.cleanups.splice(0).reverse()) fn();
    }
}

function owned(cleanup) {
    if (!current) throw new Error('made outside any owner');
    current.on_dispose(cleanup);
}

// Applies `value` now, or on every change if it's a function.
function bind(value, apply) {
    if (typeof value !== 'function') return apply(String(value ?? ''));
    const owner = current;
    owned(effect(() => owner.run(() => apply(String(value())))));
}

class Widget {
    constructor(id) {
        this.id = id;
        owned(() => host.destroy(this.id));
    }
}

export function label(text) {
    const w = new Widget(host.label());
    bind(text, (t) => host.set_text(w.id, t));
    return w;
}

export function button(text, { on_clicked } = {}) {
    const w = new Widget(host.button(''));
    bind(text, (t) => host.set_text(w.id, t));
    if (on_clicked) {
        const cb = register(() => on_clicked());
        const handler = host.connect_clicked(w.id, cb);
        owned(() => {
            host.disconnect(handler);
            unregister(cb);
        });
    }
    return w;
}

export function every(ms, fn) {
    const cb = register(() => fn());
    const timer = host.timeout(ms, cb);
    owned(() => {
        host.clear_timer(timer);
        unregister(cb);
    });
}

export function sleep(ms) {
    return new Promise((resolve) => {
        const cb = register(() => {
            host.clear_timer(timer);
            unregister(cb);
            resolve();
        });
        const timer = host.timeout(ms, cb);
    });
}

/** Runs blocking work (`read`, `sleep`, `thread`) on the thread pool. */
export function run_blocking(kind, arg = '') {
    return new Promise((resolve, reject) => {
        const cb = register((result, payload) => {
            unregister(cb);
            if (result === 'ok') resolve(payload);
            else reject(new Error(payload));
        });
        host.run_blocking(kind, String(arg), cb);
    });
}

/** Lunebar's current answer to async ownership: a generator stepped with its owner restored. */
export function task(owner, generator) {
    return new Promise((resolve, reject) => {
        const it = owner.run(() => generator());
        const step = (method, value) => {
            let next;
            try {
                next = owner.run(() => it[method](value));
            } catch (e) {
                return reject(e);
            }
            if (next.done) return resolve(next.value);
            Promise.resolve(next.value).then(
                (v) => step('next', v),
                (e) => step('throw', e),
            );
        };
        step('next', undefined);
    });
}
