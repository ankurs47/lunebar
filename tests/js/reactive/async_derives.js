// Async derives (api.md, "Async derives"): `bar.derive` with a generator.
import { host } from 'lunebar:/lunebar/core/host.js';
import { derive, effect, sleep, state } from 'lunebar';
import { assert_eq, deferred, reading, run, settle, test, thrown, wait } from '../harness.js';

test('unread, it starts nothing; read, it runs and holds what the generator returns', async () => {
    let runs = 0;
    const d = derive(function* () {
        runs++;
        yield wait(1);
        return 'done';
    });
    await wait(10);
    assert_eq(runs, 0, 'unread');
    assert_eq(d.pending.peek(), true);
    const stop = reading(() => d.get());
    await wait(20);
    assert_eq([runs, d.peek(), d.pending.peek()], [1, 'done', false]);
    stop();
});

test('re-runs on a tracked change, not on an untracked one', async () => {
    const tracked = state(1);
    const later = state(10);
    let runs = 0;
    const d = derive(function* () {
        runs++;
        const t = tracked.get();
        yield wait(1);
        return t + later.get();
    });
    const stop = reading(() => d.get());
    await wait(10);
    assert_eq([runs, d.peek()], [1, 11]);
    later.set(20);
    await wait(10);
    assert_eq(runs, 1, 'read after the yield');
    tracked.set(2);
    await wait(10);
    assert_eq([runs, d.peek()], [2, 22]);
    stop();
});

test('a change mid-run aborts it: its finally runs, its result is dropped', async () => {
    const which = state('a');
    const gates = { a: deferred(), b: deferred() };
    let ended = 0;
    const d = derive(function* () {
        const w = which.get();
        try {
            yield gates[/** @type {'a' | 'b'} */ (w)].promise;
            return w;
        } finally {
            ended++;
        }
    });
    const stop = reading(() => d.get());
    await settle();
    which.set('b');
    await settle();
    assert_eq(ended, 1, 'the first run ended');
    gates.a.resolve(undefined);
    gates.b.resolve(undefined);
    await wait(5);
    assert_eq([d.peek(), ended, d.error.peek()], ['b', 2, null]);
    stop();
});

test('a failure keeps the value and sets error; a success clears it and sets updated', async () => {
    let fail = false;
    const d = derive(function* () {
        yield wait(1);
        if (fail) throw new Error('down');
        return 'up';
    });
    const stop = reading(() => d.get());
    assert_eq(d.updated.pending.peek(), true, 'no success yet');
    await wait(10);
    const first = d.updated.peek();
    assert_eq([d.peek(), d.error.peek(), typeof first], ['up', null, 'number']);
    fail = true;
    d.refresh();
    await wait(10);
    assert_eq([d.peek(), d.error.peek()?.message], ['up', 'down']);
    fail = false;
    d.refresh();
    await wait(10);
    assert_eq(d.error.peek(), null);
    assert_eq(d.updated.peek() >= first, true);
    stop();
});

test('refresh re-runs it, and is bound', async () => {
    let runs = 0;
    const d = derive(function* () {
        yield wait(1);
        return ++runs;
    });
    const stop = reading(() => d.get());
    await wait(10);
    const { refresh } = d;
    refresh();
    await wait(10);
    assert_eq(d.peek(), 2);
    stop();
});

test('a pending read before the first yield waits quietly', async () => {
    const city = state();
    let runs = 0;
    const d = derive(function* () {
        const c = city.get();
        runs++;
        yield wait(1);
        return `weather in ${c}`;
    });
    const stop = reading(() => d.get());
    await wait(10);
    assert_eq([runs, d.pending.peek(), d.error.peek()], [0, true, null]);
    city.set('Oslo');
    await wait(10);
    assert_eq([runs, d.peek()], [1, 'weather in Oslo']);
    stop();
});

test('linger keeps it running after its last reader goes', async () => {
    let runs = 0;
    const d = derive(
        function* () {
            yield wait(1);
            return ++runs;
        },
        { linger: '40ms' },
    );
    reading(() => d.get())();
    await wait(10);
    reading(() => d.get())();
    await wait(10);
    assert_eq(runs, 1, 'still running, so not run again');
    await wait(50);
    reading(() => d.get())();
    await wait(10);
    assert_eq(runs, 2, 'stopped, so run again');
});

test('stopping cancels its run, and an unread one is freed', async () => {
    let ended = false;
    /** @type {WeakRef<object>[]} */
    const refs = [];
    const stop = (() => {
        const d = derive(function* () {
            try {
                yield sleep(1000);
            } finally {
                ended = true;
            }
        });
        refs.push(new WeakRef(d));
        return reading(() => d.get());
    })();
    await settle();
    const tokens = host.handle_counts().tokens ?? 0;
    stop();
    await settle();
    assert_eq(ended, true);
    assert_eq((host.handle_counts().tokens ?? 0) <= tokens, true, 'its calls are freed');
    host.gc();
    assert_eq(refs[0].deref(), undefined);
});

test('init is its value until the first run ends', async () => {
    const d = derive(
        function* () {
            yield wait(5);
            return 2;
        },
        { init: 1 },
    );
    const seen = /** @type {number[]} */ ([]);
    const stop = effect(() => {
        seen.push(d.get());
    });
    await wait(20);
    assert_eq(seen, [1, 2]);
    stop();
});

test('a plain derive takes no options; async functions are refused', () => {
    // @ts-expect-error: the wrong call under test
    assert_eq(thrown(() => derive(() => 1, { init: 1 })).message.startsWith('bar.derive:'), true);
    const e = thrown(() => derive(async () => 1));
    assert_eq(e.message.startsWith('bar.derive:'), true);
});

await run();
