// Waiting on several things at once (api.md, "Concurrency"): `bar.all` and `bar.race`. Each item
// is a Promise or a generator; a generator runs as a task of an owner made for it, so settling
// early disposes that owner and aborts whatever the generator was waiting on.

import { AbortError } from '../core/host.js';
import { argument } from '../validate/arguments.js';
import { current_owner, Owner } from './owner.js';
import { is_thenable } from './signal.js';
import { is_generator, run_task } from './task.js';

/** @typedef {PromiseLike<any> | Generator<unknown, any, any>} Item */

/**
 * What an item gives: a generator's return value, or a Promise's.
 *
 * @template I
 * @typedef {I extends Generator<unknown, infer R, any> ? R : Awaited<I>} Given
 */

/** @type {import('../validate/checks.js').Check} */
const items = (v) =>
    Array.isArray(v) && v.every((i) => is_generator(i) || is_thenable(i))
        ? null
        : 'a list of Promises or generators';

/**
 * `await bar.all([a, b])`: resolves with every result, in order, once all have; the first
 * rejection rejects it and cancels the rest. Rejects with an AbortError if the caller's owner is
 * disposed first.
 *
 * @template {readonly Item[] | []} L
 * @param {L} list Promises or generators, which run as tasks
 * @returns {Promise<{ -readonly [K in keyof L]: Given<L[K]> }>}
 */
export function all(list) {
    argument('bar.all', items, list);
    return settle((resolve, reject, start) => {
        const results = new Array(list.length);
        let left = list.length;
        if (left === 0) resolve(/** @type {any} */ (results));
        list.forEach((item, i) => {
            start(item).then((value) => {
                results[i] = value;
                if (--left === 0) resolve(/** @type {any} */ (results));
            }, reject);
        });
    });
}

/**
 * `await bar.race([a, b])`: settles like the first of them to settle, and cancels the others.
 * Rejects with an AbortError if the caller's owner is disposed first; with no items it stays
 * pending until then.
 *
 * @template {readonly Item[] | []} L
 * @param {L} list Promises or generators, which run as tasks
 * @returns {Promise<Given<L[number]>>}
 */
export function race(list) {
    argument('bar.race', items, list);
    return settle((resolve, reject, start) => {
        for (const item of list) start(item).then(resolve, reject);
    });
}

/**
 * Runs `begin` with a `start` that makes each item a Promise under an owner of its own. At the
 * moment the result settles, the owners of generators still running are disposed. A Promise that
 * was already running keeps running (its own owner decides), but its result is ignored.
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
    let finished = false;
    let forget = () => {};
    const finish = () => {
        if (finished) return;
        finished = true;
        forget();
        for (const child of running) child.dispose();
    };
    return new Promise((resolve, reject) => {
        /** @param {unknown} error */
        const fail = (error) => {
            finish();
            reject(error);
        };
        /** @param {R} value */
        const succeed = (value) => {
            finish();
            resolve(value);
        };
        forget = caller.on_cleanup(() => fail(new AbortError()));
        /** @param {unknown} item */
        const start = (item) => {
            if (!is_generator(item)) return Promise.resolve(item);
            const child = new Owner(caller);
            running.add(child);
            const task = run_task(item, child);
            // A generator that returned leaves its owner under the caller's: what it started lives
            // as long as that. One that threw stays in `running`, so it is disposed with the rest
            // and what it started before throwing doesn't outlive the call.
            task.then(
                () => running.delete(child),
                () => {},
            );
            return task;
        };
        begin(succeed, fail, start);
    });
}
