// bar.all and bar.race (#204): generators run as tasks of a child owner, so the ones left behind
// are aborted when the call settles.

import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
import { AbortError, all, race, sleep } from 'lunebar';
import { assert_eq, deferred, rejection, run, test, wait } from './harness.js';

/**
 * A generator that sleeps, then returns `value`; `log` records how it ended.
 *
 * @param {string[]} log
 * @param {string} value
 * @param {number} ms
 */
function* nap(log, value, ms) {
    try {
        yield sleep(ms / 1000);
        log.push(`${value} done`);
        return value;
    } finally {
        log.push(`${value} ended`);
    }
}

test('all resolves with the results in order, Promises and generators mixed', async () => {
    /** @type {string[]} */
    const log = [];
    const results = await all([nap(log, 'a', 30), Promise.resolve('b'), nap(log, 'c', 5)]);
    assert_eq(results, ['a', 'b', 'c']);
});

test('all of nothing resolves with an empty list', async () => {
    assert_eq(await all([]), []);
});

test('the first failure rejects all and aborts the generators still waiting', async () => {
    /** @type {string[]} */
    const log = [];
    const failed = new Error('boom');
    /** @returns {Generator<unknown, string>} */
    function* fails() {
        yield sleep(0.01);
        throw failed;
    }
    const error = await rejection(all([nap(log, 'slow', 500), fails()]));
    assert_eq(error, failed);
    await wait(10);
    assert_eq(log, ['slow ended']);
});

test('race settles like the first, and aborts the others', async () => {
    /** @type {string[]} */
    const log = [];
    assert_eq(await race([nap(log, 'slow', 500), nap(log, 'fast', 5)]), 'fast');
    await wait(10);
    assert_eq(log.includes('slow ended'), true, 'the loser ended');
    assert_eq(log.includes('slow done'), false, 'the loser did not finish');
});

test('race rejects when the first to settle rejects', async () => {
    const failed = new Error('first');
    const error = await rejection(race([nap([], 'slow', 500), Promise.reject(failed)]));
    assert_eq(error, failed);
});

test('disposing the caller rejects with an AbortError and ends the generators', async () => {
    /** @type {string[]} */
    const log = [];
    const owner = new Owner(current_owner());
    const call = owner.run(() => race([nap(log, 'a', 500), deferred().promise]));
    owner.dispose();
    assert_eq((await rejection(call)) instanceof AbortError, true);
    assert_eq(log, ['a ended']);
});

test('arguments are checked', async () => {
    for (const f of [all, race]) {
        let message = '';
        try {
            f(/** @type {any} */ (5)); // a wrong argument, on purpose
        } catch (e) {
            message = String(/** @type {Error} */ (e).message);
        }
        assert_eq(message.includes('a list of Promises or generators'), true, message);
    }
});

await run();
