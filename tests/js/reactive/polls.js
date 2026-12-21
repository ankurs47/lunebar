// Timers and polls (api.md, "Time and polling").
import { Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { clock, resumed } from 'lunebar:/lunebar/reactive/schedule.js';
import { after, effect, every, poll, sleep, state } from 'lunebar';
import { assert_eq, live, rejection, run, settle, test, thrown, wait } from '../harness.js';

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

test('a run that ends after its owner went schedules no next tick', async () => {
    await settle();
    const before = live('timers');
    const owner = new Owner();
    const p = owner.run(() => {
        const p = poll('1h', () => 1);
        effect(() => p.get());
        return p;
    });
    owner.dispose();
    await settle();
    assert_eq([p.peek(), live('timers')], [1, before]);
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

test('read again while fresh, a poll still ticks at its interval', async () => {
    let runs = 0;
    const p = poll('40ms', () => ++runs);
    effect(() => p.get())();
    await settle();
    const stop = effect(() => p.get());
    await settle();
    assert_eq(runs, 1, 'fresh value');
    await wait(60);
    assert_eq(runs, 2, 'ticked');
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

test('refresh runs now, cancelling a run going on; stopping cancels a waiting run', async () => {
    let runs = 0;
    let finished = 0;
    const p = poll('1h', function* () {
        runs++;
        yield sleep('10ms');
        finished++;
        return runs;
    });
    const stop = effect(() => p.get());
    await wait(20);
    const { refresh } = p;
    refresh();
    await wait(20);
    assert_eq([runs, p.peek()], [2, 2]);
    p.refresh();
    await settle();
    p.refresh();
    await settle();
    stop();
    await wait(20);
    assert_eq(
        [runs, finished],
        [4, 2],
        'the third run was cancelled by the fourth, and it by the stop',
    );
});

test('a poll re-runs when what it read before its first yield changes', async () => {
    const city = state('Oslo');
    const later = state(0);
    /** @type {string[]} */
    const asked = [];
    const p = poll('1h', function* () {
        const c = city.get();
        asked.push(c);
        yield sleep('1ms');
        return `${c} ${later.get()}`;
    });
    const stop = effect(() => p.get());
    await wait(10);
    later.set(1);
    await wait(10);
    city.set('Lima');
    await wait(10);
    assert_eq([asked, p.peek()], [['Oslo', 'Lima'], 'Lima 1']);
    stop();
});

test('a poll that reads a pending signal waits for it, quietly', async () => {
    const token = state();
    let runs = 0;
    const p = poll('10ms', () => {
        const t = token.get();
        runs++;
        return t;
    });
    const stop = effect(() => p.get());
    await wait(30);
    assert_eq([runs, p.pending.peek(), p.error.peek()], [0, true, null]);
    token.set('k');
    await settle();
    assert_eq([runs, p.peek()], [1, 'k']);
    stop();
});

test('updated is the time of the last success, pending until one', async () => {
    let fail = false;
    const p = poll('1h', () => {
        if (fail) throw new Error('expected in this test');
        return 1;
    });
    assert_eq(p.updated.pending.peek(), true);
    const stop = effect(() => p.get());
    await settle();
    const first = p.updated.peek();
    assert_eq(Math.abs(Date.now() - first) < 1000, true);
    fail = true;
    await wait(2);
    p.refresh();
    await settle();
    assert_eq([p.updated.peek(), p.error.peek() !== null], [first, true], 'a failure keeps it');
    stop();
});

test('linger keeps a poll running after its last reader goes', async () => {
    let runs = 0;
    const p = poll('15ms', () => ++runs, { linger: '40ms' });
    effect(() => p.get())();
    await wait(35);
    assert_eq(runs >= 2, true, `ran ${runs} times while lingering`);
    await wait(40);
    const seen = runs;
    await wait(40);
    assert_eq(runs, seen, 'stopped after the linger');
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

/**
 * Stands in for a suspend `seconds` long: the wall clock gains them on the monotonic one, which
 * stops while the machine sleeps. Returns what undoes it.
 *
 * @param {number} seconds
 */
function suspend(seconds) {
    const real = clock.real_us;
    clock.real_us = () => real() + seconds * 1e6;
    return () => {
        clock.real_us = real;
    };
}

test('on resume, a waiting poll runs at once if its value is older than its interval', async () => {
    const dbus = live('dbus');
    const runs = { plain: 0, aligned: 0 };
    const plain = poll('1h', () => ++runs.plain);
    const aligned = poll('1h', () => ++runs.aligned, { align: true });
    const stop = effect(() => [plain.get(), aligned.get()]);
    await settle();
    assert_eq(live('dbus'), dbus + 1, 'one resume watch while polls run');
    resumed();
    await wait(20);
    assert_eq(runs, { plain: 1, aligned: 1 }, 'fresh after a short sleep');
    const undo = suspend(2 * 3600);
    resumed();
    await wait(20);
    assert_eq(runs, { plain: 2, aligned: 2 }, 'stale after a long one');
    stop();
    undo();
    await settle();
    assert_eq(live('dbus'), dbus, 'the watch closes with the last poll');
});

test('read again after a suspend, a stopped poll counts the time slept', async () => {
    let runs = 0;
    const p = poll('1h', () => ++runs);
    effect(() => p.get())();
    await settle();
    const undo = suspend(2 * 3600);
    const stop = effect(() => p.get());
    await settle();
    assert_eq(runs, 2, 'ran at once');
    stop();
    undo();
});

test('a zero interval is an error', () => {
    assert_eq(
        thrown(() => poll(0, () => 1)).message,
        'bar.poll: the interval: expected an interval above 0, got 0',
    );
});

await run();
