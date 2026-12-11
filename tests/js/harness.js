// A small test harness for JS test modules, run by `lunebar --test <file>` (tests/js.rs). A module
// registers tests with `test`, then ends with `await run()`, which throws (failing the process) if
// any failed. Each test runs under an owner of its own, disposed after it.

import { effect } from 'lunebar:/lunebar/effect.js';
import { host, subscribe } from 'lunebar:/lunebar/host.js';
import { current_owner, Owner, root } from 'lunebar:/lunebar/owner.js';
import { info } from 'lunebar:/lunebar/paths.js';
import { error_text } from 'lunebar:/lunebar/report.js';

/** @type {{ name: string, fn: () => unknown }[]} */
const tests = [];

/**
 * @param {string} name
 * @param {() => unknown} fn may be async
 */
export function test(name, fn) {
    tests.push({ name, fn });
}

export async function run() {
    const failed = [];
    for (const { name, fn } of tests) {
        const owner = new Owner(root);
        try {
            await owner.run(fn);
            host.print(`ok - ${name}`, false);
        } catch (e) {
            failed.push(name);
            host.print(`not ok - ${name}: ${error_text(e)}`, true);
        } finally {
            owner.dispose();
        }
    }
    if (failed.length > 0) throw new Error(`${failed.length} of ${tests.length} failed`);
}

/**
 * Skips the whole module (exit 77) unless there is a display: for tests that build widgets. The
 * throw stops the module; the runner keeps the first status.
 */
export function needs_display() {
    if (info.display) return;
    host.exit(77);
    throw new Error('skipped: no display');
}

/** Resolves once the main loop is idle: pending flushes and timers already due have run. */
export function settle() {
    return new Promise((resolve) => subscribe(null, 'idle', ['low'], () => resolve(undefined)));
}

/**
 * Resolves after `ms` milliseconds of main loop.
 *
 * @param {number} ms
 */
export function wait(ms) {
    return new Promise((resolve) => setTimeout(resolve, ms));
}

/**
 * What `fn()` throws; throws itself when `fn` returns.
 *
 * @param {() => unknown} fn
 * @returns {Error}
 */
export function thrown(fn) {
    try {
        fn();
    } catch (e) {
        return /** @type {Error} a test throws Errors */ (e);
    }
    throw new Error('expected a throw');
}

/**
 * What `promise` rejects with; throws when it resolves.
 *
 * @param {Promise<unknown>} promise
 * @returns {Promise<Error>}
 */
export async function rejection(promise) {
    try {
        await promise;
    } catch (e) {
        return /** @type {Error} a test rejects with Errors */ (e);
    }
    throw new Error('expected a rejection');
}

/**
 * Resolves once `done()` holds, checking every 10 ms of main loop; throws after `ms`.
 *
 * @param {() => boolean} done
 * @param {number} [ms]
 */
export async function until(done, ms = 3000) {
    for (let waited = 0; !done(); waited += 10) {
        if (waited > ms) throw new Error('timed out waiting');
        await wait(10);
    }
}

/**
 * Runs `fn` as an effect under an owner of its own; returns what disposes it.
 *
 * @param {() => unknown} fn
 */
export function reading(fn) {
    const owner = new Owner(current_owner());
    owner.run(() => effect(fn));
    return () => owner.dispose();
}

/** A Promise and the functions that settle it. */
export function deferred() {
    let resolve = (/** @type {any} */ _) => {};
    let reject = (/** @type {any} */ _) => {};
    const promise = new Promise((ok, fail) => {
        resolve = ok;
        reject = fail;
    });
    return { promise, resolve, reject };
}

/**
 * How many host handles of `kind` are live (`'widgets'`, `'tokens'`), for leak checks.
 *
 * @param {string} kind
 */
export function live(kind) {
    return host.handle_counts()[kind] ?? 0;
}

/**
 * `value`, or a throw when it's null or undefined: for what a test knows is there.
 *
 * @template T
 * @param {T} value
 * @returns {NonNullable<T>}
 */
export function present(value) {
    if (value === null || value === undefined) throw new Error(`expected a value, got ${value}`);
    return value;
}

/**
 * Throws unless `actual` and `expected` are equal: `Object.is`, or equal JSON for objects.
 *
 * @param {unknown} actual
 * @param {unknown} expected
 * @param {string} [what]
 */
export function assert_eq(actual, expected, what = 'value') {
    const same =
        Object.is(actual, expected) ||
        (typeof actual === 'object' && JSON.stringify(actual) === JSON.stringify(expected));
    if (!same) {
        throw new Error(
            `${what}: expected ${JSON.stringify(expected)}, got ${JSON.stringify(actual)}`,
        );
    }
}
