// Sources, families and history: work that runs only while read (api.md, "Reactivity").

import { seconds } from 'resource:///dev/lunebar/js/lunebar/time.js';
import { derive, effect, family, history, on_cleanup, source, state } from 'lunebar';
import { assert_eq, run, settle, test, wait } from './harness.js';

/** A source counting its starts and stops, set to `value` when started. */
function counted(value = 'fresh', opts = {}) {
    const counts = { starts: 0, stops: 0 };
    const signal = source({
        init: 'init',
        ...opts,
        start: (set) => {
            counts.starts++;
            set(value);
            on_cleanup(() => counts.stops++);
        },
    });
    return { signal, counts };
}

test('a source starts with its first subscriber and stops with its last', () => {
    const { signal, counts } = counted();
    assert_eq(signal.get(), 'init', 'read outside a computation');
    assert_eq(counts.starts, 0);
    const stop = effect(() => signal.get());
    assert_eq([counts.starts, signal.peek()], [1, 'fresh']);
    const stop2 = effect(() => signal.get());
    stop();
    assert_eq(counts, { starts: 1, stops: 0 });
    stop2();
    assert_eq(counts.stops, 1);
    assert_eq(signal.peek(), 'fresh', 'stopped, it keeps its last value');
});

test('an unread derive keeps nothing running', () => {
    const { signal, counts } = counted();
    const upper = derive(() => signal.get().toUpperCase());
    assert_eq(upper.get(), 'INIT');
    assert_eq(counts.starts, 0, 'unread');
    const stop = effect(() => upper.get());
    assert_eq([counts.starts, upper.peek()], [1, 'FRESH']);
    stop();
    assert_eq(counts.stops, 1);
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
    const s = source({
        start: function* (set) {
            yield wait(5);
            set('late');
        },
    });
    assert_eq(await s.ready(), 'late');
});

test('a family shares one signal per key and forgets unread ones', async () => {
    const made = [];
    const value = family((query, every = 30) => {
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
