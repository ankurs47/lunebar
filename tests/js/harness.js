// A small test harness for JS test modules, run by `lunebar --test <file>` (tests/js.rs). A module
// registers tests with `test`, then ends with `await run()`, which throws (failing the process) if
// any failed. Each test runs under an owner of its own, disposed after it.
import { host, once } from 'lunebar:/lunebar/host.js';
import { Owner, root } from 'lunebar:/lunebar/owner.js';
import { info } from 'lunebar:/lunebar/paths.js';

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
            const text =
                e instanceof Error ? `${e.name}: ${e.message}\n${e.stack ?? ''}` : String(e);
            host.print(`not ok - ${name}: ${text}`, true);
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
    return new Promise((resolve) =>
        host.idle(
            'low',
            once(() => resolve(undefined)),
        ),
    );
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
