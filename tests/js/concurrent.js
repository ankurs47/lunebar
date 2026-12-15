// bar.all and bar.race (#204): generators run as tasks of a child owner, so the ones left behind
// are aborted when the call settles.
import { abortable } from 'lunebar:/lunebar/abortable.js';
import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
import { AbortError, all, on_cleanup, race, sleep } from 'lunebar';
import { assert_eq, deferred, live, rejection, run, test, wait } from './harness.js';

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

/**
 * A generator that waits on a host call (holding a cancel token) that never ends.
 *
 * @param {string[]} log
 */
function* hang(log) {
    try {
        yield abortable(() => new Promise(() => {}));
    } finally {
        log.push('hang ended');
    }
}

test('all resolves with the results in order, Promises and generators mixed', async () => {
    /** @type {string[]} */
    const log = [];
    const results = await all([nap(log, 'a', 30), Promise.resolve(2), nap(log, 'c', 5)]);
    assert_eq(results, ['a', 2, 'c']);
});

test('all of nothing resolves with an empty list', async () => {
    assert_eq(await all([]), []);
});

test('the first failure rejects all and aborts the generators still waiting', async () => {
    /** @type {string[]} */
    const log = [];
    const tokens = live('tokens');
    const failed = new Error('boom');
    /** @returns {Generator<unknown, string>} */
    function* fails() {
        yield sleep(0.01);
        throw failed;
    }
    const error = await rejection(all([nap(log, 'slow', 500), hang(log), fails()]));
    assert_eq(error, failed);
    assert_eq(log.sort(), ['hang ended', 'slow ended'], 'aborted at once');
    assert_eq(live('tokens'), tokens, 'the aborted call’s token is freed');
});

test('a generator that threw is disposed too: what it started is stopped', async () => {
    let stopped = false;
    const failed = new Error('boom');
    /** @returns {Generator<unknown, string>} */
    function* fails() {
        on_cleanup(() => {
            stopped = true;
        });
        yield sleep(0.01);
        throw failed;
    }
    assert_eq(await rejection(all([fails()])), failed);
    assert_eq(stopped, true, 'its owner was disposed');
});

test('a generator that returned keeps what it started until the caller ends', async () => {
    const owner = new Owner(current_owner());
    let stopped = false;
    function* finishes() {
        on_cleanup(() => {
            stopped = true;
        });
        yield sleep(0.001);
        return 1;
    }
    await owner.run(() => race([finishes(), nap([], 'slow', 500)]));
    assert_eq(stopped, false, 'still running');
    owner.dispose();
    assert_eq(stopped, true, 'stopped with the caller');
});

test('race settles like the first, and aborts the others', async () => {
    /** @type {string[]} */
    const log = [];
    const tokens = live('tokens');
    assert_eq(await race([nap(log, 'slow', 500), hang(log), nap(log, 'fast', 5)]), 'fast');
    assert_eq(log.includes('slow ended') && log.includes('hang ended'), true, 'losers ended');
    assert_eq(log.includes('slow done'), false, 'the loser did not finish');
    assert_eq(live('tokens'), tokens, 'the loser’s token is freed');
});

test('race rejects when the first to settle rejects, and aborts the others', async () => {
    /** @type {string[]} */
    const log = [];
    const failed = new Error('first');
    const error = await rejection(race([nap(log, 'slow', 500), Promise.reject(failed)]));
    assert_eq(error, failed);
    assert_eq(log, ['slow ended']);
});

test('race of nothing stays pending until the caller is disposed', async () => {
    const owner = new Owner(current_owner());
    let settled = false;
    const call = owner.run(() => race([]));
    call.then(
        () => (settled = true),
        () => (settled = true),
    );
    await wait(10);
    assert_eq(settled, false, 'pending');
    owner.dispose();
    assert_eq((await rejection(call)) instanceof AbortError, true);
});

test('disposing the caller rejects with an AbortError and ends the generators', async () => {
    /** @type {string[]} */
    const log = [];
    const tokens = live('tokens');
    const owner = new Owner(current_owner());
    const call = owner.run(() => race([nap(log, 'a', 500), hang(log), deferred().promise]));
    owner.dispose();
    assert_eq((await rejection(call)) instanceof AbortError, true);
    assert_eq(log.sort(), ['a ended', 'hang ended']);
    assert_eq(live('tokens'), tokens, 'no token left');
});

test('under a disposed owner they reject without starting the generators', async () => {
    const owner = new Owner(current_owner());
    owner.dispose();
    let started = false;
    function* never() {
        started = true;
        yield sleep(1);
    }
    for (const f of [all, race]) {
        const error = await rejection(owner.run(() => f([never()])));
        assert_eq(error instanceof AbortError, true, `${f.name}: AbortError`);
    }
    assert_eq(started, false, 'not started');
});

test('arguments are checked', () => {
    const bad = [5, [() => 1], [1], [function* () {}]];
    for (const f of [all, race]) {
        for (const value of bad) {
            let message = '';
            try {
                f(/** @type {any} */ (value)); // a wrong argument, on purpose
            } catch (e) {
                message = String(/** @type {Error} */ (e).message);
            }
            assert_eq(
                message.includes('a list of Promises or generators'),
                true,
                `${f.name}(${String(value)}): ${message}`,
            );
        }
    }
});

await run();
