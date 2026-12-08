// Sources, families and history: work that runs only while read (api.md, "Reactivity").

import { Readers } from 'lunebar:/lunebar/source.js';
import { seconds } from 'lunebar:/lunebar/time.js';
import { derive, effect, family, history, on_cleanup, source, state } from 'lunebar';
import { assert_eq, run, settle, test, wait } from './harness.js';

/** A source counting its starts and stops, set to `value` when started. */
function counted(value = 'fresh', opts = {}) {
    const counts = { starts: 0, stops: 0 };
    const start = (/** @type {(v: any) => void} */ set) => {
        counts.starts++;
        set(value);
        on_cleanup(() => counts.stops++);
    };
    const signal = source(start, { init: 'init', ...opts });
    return { signal, counts };
}

test('a source starts with its first subscriber and stops with its last', async () => {
    const { signal, counts } = counted();
    assert_eq(signal.get(), 'init', 'read outside a computation');
    assert_eq(counts.starts, 0);
    const stop = effect(() => signal.get());
    assert_eq([counts.starts, signal.peek()], [1, 'fresh']);
    const stop2 = effect(() => signal.get());
    stop();
    await settle();
    assert_eq(counts, { starts: 1, stops: 0 });
    stop2();
    assert_eq(counts.stops, 0, 'not inside the callback that stopped the last reader');
    await settle();
    assert_eq(counts.stops, 1);
    assert_eq(signal.peek(), 'fresh', 'stopped, it keeps its last value');
});

test('an unread derive keeps nothing running', async () => {
    const { signal, counts } = counted();
    const upper = derive(() => signal.get().toUpperCase());
    assert_eq(upper.get(), 'INIT');
    assert_eq(counts.starts, 0, 'unread');
    const stop = effect(() => upper.get());
    assert_eq([counts.starts, upper.peek()], [1, 'FRESH']);
    stop();
    await settle();
    assert_eq(counts.stops, 1);
});

test('a source keeps running while its only reader runs again', async () => {
    const tick = state(0);
    const read = counted();
    effect(() => read.signal.get() + tick.get());
    const through = counted();
    const joined = derive(() => through.signal.get() + tick.get());
    /** @type {unknown[]} */
    const seen = [];
    effect(() => seen.push(joined.get()));
    tick.set(1);
    await settle();
    tick.set(2);
    await settle();
    assert_eq(read.counts, { starts: 1, stops: 0 }, 'read by an effect');
    assert_eq(through.counts, { starts: 1, stops: 0 }, 'read through a derive');
    assert_eq(seen, ['fresh0', 'fresh1', 'fresh2']);
});

test('readers: first and last once each, a re-read in between counts the same', async () => {
    /** @type {string[]} */
    const seen = [];
    const readers = new Readers(
        () => seen.push('first'),
        () => seen.push('last'),
    );
    assert_eq(readers.read(), false, 'outside a computation');
    const tick = state(0);
    const stop = effect(() => {
        tick.get();
        readers.read();
    });
    tick.set(1);
    await settle();
    const release = readers.add();
    stop();
    release();
    assert_eq(seen, ['first'], 'not inside the callback that ended the last');
    await settle();
    assert_eq(seen, ['first', 'last']);
});

test('a source stops when its reader switches to something else', async () => {
    const { signal, counts } = counted();
    const which = state(true);
    effect(() => (which.get() ? signal.get() : null));
    which.set(false);
    await settle();
    assert_eq(counts, { starts: 1, stops: 1 });
    which.set(true);
    await settle();
    assert_eq(counts, { starts: 2, stops: 1 }, 'and starts again when read again');
});

test('linger keeps a source running after its last subscriber', async () => {
    const { signal, counts } = counted('fresh', { linger: '50ms' });
    effect(() => signal.get())();
    const again = effect(() => signal.get());
    assert_eq(counts, { starts: 1, stops: 0 }, 'resubscribed within linger');
    again();
    await wait(80);
    assert_eq(counts.stops, 1);
});

test('ready() starts a stopped source for its first value', async () => {
    const plain = state(3);
    assert_eq(await plain.ready(), 3);
    const s = source(function* (set) {
        yield wait(5);
        set('late');
    });
    assert_eq(await s.ready(), 'late');
});

test('a family shares one signal per key and forgets unread ones', async () => {
    /** @type {[string, number][]} */
    const made = [];
    const value = family((/** @type {string} */ query, every = 30) => {
        made.push([query, every]);
        return state(`${query}@${every}`);
    });
    const cpu = value('cpu');
    assert_eq(value('cpu') === cpu, true, 'same key, same signal');
    assert_eq(value('cpu') === value('cpu', 60), false, 'another key');
    const stop = effect(() => value('cpu').get());
    assert_eq(value('cpu').peek(), 'cpu@30');
    assert_eq(made, [['cpu', 30]], 'made when first read');
    stop();
    await settle();
    effect(() => value('cpu').get());
    assert_eq(made.length, 2, 'made again after being dropped');
});

test('history keeps the last n values while read', async () => {
    const s = state(1);
    const last = history(s, 3);
    effect(() => last.get());
    for (const v of [2, 3, 4]) {
        s.set(v);
        await settle();
    }
    assert_eq(last.peek(), [2, 3, 4]);
});

test('durations', () => {
    assert_eq([seconds(5), seconds('500ms'), seconds('2m'), seconds('1.5h')], [5, 0.5, 120, 5400]);
    let error = '';
    try {
        seconds('5 minutes');
    } catch (e) {
        error = String(e);
    }
    assert_eq(error.includes("'5 minutes' isn't a duration"), true, error);
});

await run();
