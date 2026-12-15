// Waiting on several things at once (api.md, "Concurrency"): `bar.all` and `bar.race`. Each item
// is a Promise or a generator; a generator runs as a task of an owner made for it, so settling
// early disposes that owner and aborts whatever the generator was waiting on.
import { argument } from './arguments.js';
import { AbortError } from './host.js';
import { current_owner, Owner } from './owner.js';
import { is_generator, run_task } from './task.js';

/** @type {import('./checks.js').Check} */
const items = (v) =>
    Array.isArray(v) && v.every((i) => is_generator(i) || i instanceof Promise)
        ? null
        : 'a list of Promises or generators';

/**
 * `await bar.all([a, b])`: resolves with every result, in order, once all have; the first
 * rejection rejects it and cancels the rest. Rejects with an AbortError if the caller's owner is
 * disposed first.
 *
 * @template T
 * @param {(Promise<T> | Generator<unknown, T>)[]} list Promises or generators, which run as tasks
 * @returns {Promise<T[]>}
 */
export function all(list) {
    argument('bar.all', items, list);
    return settle((resolve, reject, start) => {
        /** @type {T[]} */
        const results = new Array(list.length);
        let left = list.length;
        if (left === 0) resolve(results);
        list.forEach((item, i) => {
            start(item).then((value) => {
                results[i] = value;
                if (--left === 0) resolve(results);
            }, reject);
        });
    });
}

/**
 * `await bar.race([a, b])`: settles like the first of them to settle, and cancels the others.
 * Rejects with an AbortError if the caller's owner is disposed first.
 *
 * @template T
 * @param {(Promise<T> | Generator<unknown, T>)[]} list Promises or generators, which run as tasks
 * @returns {Promise<T>}
 */
export function race(list) {
    argument('bar.race', items, list);
    return settle((resolve, reject, start) => {
        for (const item of list) start(item).then(resolve, reject);
    });
}

/**
 * Runs `begin` with a `start` that makes each item a Promise under an owner of its own. Once the
 * result settles, the owners of items still running are disposed. A Promise that was already
 * running keeps running (its own owner decides), but its result is ignored.
 *
 * @template R
 * @param {(
 *   resolve: (value: R) => void,
 *   reject: (error: unknown) => void,
 *   start: (item: any) => Promise<any>,
 * ) => void} begin
 * @returns {Promise<R>}
 */
function settle(begin) {
    const caller = current_owner();
    if (caller.disposed) return Promise.reject(new AbortError());
    /** @type {Set<Owner>} owners of the generators still running */
    const running = new Set();
    let forget = () => {};
    const result = new Promise((resolve, reject) => {
        forget = caller.on_cleanup(() => reject(new AbortError()));
        /** @param {unknown} item */
        const start = (item) => {
            if (!is_generator(item)) return Promise.resolve(item);
            const child = new Owner(caller);
            running.add(child);
            const task = run_task(item, child);
            const done = () => running.delete(child);
            task.then(done, done);
            return task;
        };
        begin(resolve, reject, start);
    });
    // A finished generator's owner stays under the caller's: what it started lives as long as that.
    const finish = () => {
        forget();
        for (const child of running) child.dispose();
    };
    result.then(finish, finish);
    return /** @type {Promise<R>} */ (result);
}
