// Timers and polls (api.md, "Time and polling").
import { Owner } from 'lunebar:/lunebar/owner.js';
import { after, effect, every, poll, sleep } from 'lunebar';
import { assert_eq, run, settle, test, wait } from './harness.js';

/** @param {Promise<unknown>} promise */
async function rejection(promise) {
    try {
        await promise;
    } catch (e) {
        return /** @type {Error} */ (e);
    }
    throw new Error('expected a rejection');
}

test('sleep resolves after its time, and rejects when its owner goes first', async () => {
    const start = Date.now();
    await sleep('20ms');
    assert_eq(Date.now() - start >= 19, true, 'waited');
    const owner = new Owner();
    const pending = owner.run(() => sleep(10));
    owner.dispose();
    assert_eq((await rejection(pending)).name, 'AbortError');
});

test('after and every stop with their owner, or when cancelled', async () => {
    const owner = new Owner();
    const ran = { after: 0, every: 0, cancelled: 0 };
    owner.run(() => {
        after('10ms', () => ran.after++);
        every('10ms', () => ran.every++);
        after('10ms', () => ran.cancelled++)();
    });
    await wait(45);
    assert_eq(ran.after, 1);
    assert_eq(ran.every >= 2, true, `every ran ${ran.every} times`);
    assert_eq(ran.cancelled, 0);
    owner.dispose();
    const seen = ran.every;
    await wait(30);
    assert_eq(ran.every, seen, 'stopped with its owner');
});

test('a poll runs only while read, and keeps its value when stopped', async () => {
    let runs = 0;
    const p = poll('20ms', () => ++runs, { init: 0 });
    await wait(30);
    assert_eq(runs, 0, 'unread');
    const stop = effect(() => p.get());
    await settle();
    assert_eq(p.peek(), 1, 'runs at once when read');
    await wait(50);
    assert_eq(runs >= 3, true, `ran ${runs} times`);
    stop();
    const seen = runs;
    await wait(50);
    assert_eq(runs, seen, 'stopped');
    assert_eq(p.peek(), seen, 'keeps its last value');
});

test('read again, a poll runs at once only when its value is older than the interval', async () => {
    let runs = 0;
    const p = poll('80ms', () => ++runs);
    effect(() => p.get())();
    await settle();
    effect(() => p.get())();
    await settle();
    assert_eq(runs, 1, 'fresh value');
    await wait(90);
    const stop = effect(() => p.get());
    await settle();
    assert_eq(runs, 2, 'stale value');
    stop();
});

test('runs never overlap; a slow run delays the next', async () => {
    let active = 0;
    let most = 0;
    const p = poll('5ms', function* () {
        most = Math.max(most, ++active);
        try {
            yield wait(25);
        } finally {
            active--;
        }
    });
    const stop = effect(() => p.get());
    await wait(90);
    stop();
    assert_eq(most, 1);
});

test('a failure keeps the last value and sets error until a run succeeds', async () => {
    let fail = false;
    const p = poll('15ms', async () => {
        if (fail) throw new Error('down');
        return 'up';
    });
    const stop = effect(() => p.get());
    await wait(5);
    assert_eq([p.peek(), p.error.peek()], ['up', null]);
    fail = true;
    await wait(25);
    assert_eq(p.peek(), 'up', 'kept');
    assert_eq(p.error.peek()?.message, 'down');
    fail = false;
    await wait(25);
    assert_eq(p.error.peek(), null, 'cleared');
    stop();
});

test('refresh runs now; stopping cancels a waiting run', async () => {
    let runs = 0;
    let finished = 0;
    const p = poll('1h', function* () {
        runs++;
        yield wait(10);
        finished++;
        return runs;
    });
    const stop = effect(() => p.get());
    await wait(20);
    p.refresh();
    await wait(20);
    assert_eq([runs, p.peek()], [2, 2]);
    p.refresh();
    stop();
    await wait(20);
    assert_eq([runs, finished], [3, 2], 'the third run was cancelled');
});

test('align ticks on wall-clock multiples', async () => {
    /** @type {number[]} */
    const times = [];
    const p = poll('50ms', () => times.push(Date.now() % 50), { align: true });
    const stop = effect(() => p.get());
    await wait(130);
    stop();
    assert_eq(times.length >= 3, true, `ran ${times.length} times`);
    for (const t of times.slice(1)) assert_eq(t < 15, true, `${t} ms past a multiple`);
});

test('intervals of a second or more tick on shared whole-second wakeups', async () => {
    let runs = 0;
    const p = poll(1, () => ++runs);
    const stop = effect(() => p.get());
    await wait(2300);
    stop();
    assert_eq(runs >= 2 && runs <= 3, true, `ran ${runs} times`);
});

test('a zero interval is an error', () => {
    try {
        poll(0, () => 1);
    } catch (e) {
        assert_eq(/** @type {Error} */ (e).message, "poll: the interval can't be 0");
        return;
    }
    throw new Error('expected a throw');
});

await run();
