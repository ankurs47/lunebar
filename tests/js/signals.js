// State, derive, effect and the flush (api.md, "Reactivity").

import { flush } from 'resource:///dev/lunebar/js/lunebar/effect.js';
import { derive, effect, on_cleanup, state } from 'lunebar';
import { assert_eq, run, settle, test } from './harness.js';

test('set changes the value at once', () => {
    const s = state(1);
    s.set(2);
    assert_eq(s.get(), 2);
    s.update((x) => x + 1);
    assert_eq(s.peek(), 3);
});

test('effects run now, then once per flush however many sets', async () => {
    const a = state(1);
    const b = state(10);
    const seen = [];
    effect(() => seen.push(a.get() + b.get()));
    a.set(2);
    b.set(20);
    a.set(3);
    assert_eq(seen, [11], 'before the flush');
    await settle();
    assert_eq(seen, [11, 23], 'after it');
});

test('an equal set does nothing; NaN equals NaN', async () => {
    const s = state(Number.NaN);
    let runs = 0;
    effect(() => {
        s.get();
        runs++;
    });
    s.set(Number.NaN);
    await settle();
    assert_eq(runs, 1);
});

test('equals: false notifies on every set', async () => {
    const s = state(1, { equals: false });
    let runs = 0;
    effect(() => {
        s.get();
        runs++;
    });
    s.set(1);
    await settle();
    assert_eq(runs, 2);
});

test('a derive is lazy and cached', () => {
    const s = state(2);
    let computed = 0;
    const d = derive(() => {
        computed++;
        return s.get() * 2;
    });
    assert_eq(computed, 0, 'before a read');
    assert_eq(d.get(), 4);
    assert_eq(d.get(), 4);
    assert_eq(computed, 1, 'after two reads');
    s.set(3);
    assert_eq(d.peek(), 6, 'unsubscribed, read after a set');
    assert_eq(computed, 2);
});

test('a derive that comes out equal stops the update', async () => {
    const n = state(1);
    const odd = n.map((x) => x % 2 === 1);
    let runs = 0;
    effect(() => {
        odd.get();
        runs++;
    });
    n.set(3);
    await settle();
    assert_eq(runs, 1);
});

test('nothing sees a mix of old and new values', async () => {
    const a = state(1);
    const double = a.map((x) => x * 2);
    const plus = a.map((x) => x + 1);
    const seen = [];
    effect(() => seen.push([a.get(), double.get(), plus.get()]));
    a.set(5);
    await settle();
    assert_eq(seen, [
        [1, 2, 2],
        [5, 10, 6],
    ]);
});

test('an effect drops what it no longer reads', async () => {
    const which = state(true);
    const a = state('a');
    const b = state('b');
    let runs = 0;
    effect(() => {
        runs++;
        return which.get() ? a.get() : b.get();
    });
    which.set(false);
    await settle();
    a.set('a2');
    await settle();
    assert_eq(runs, 2, 'a no longer re-runs it');
    b.set('b2');
    await settle();
    assert_eq(runs, 3);
});

test('cleanups run before a re-run and on stop; children are disposed', async () => {
    const s = state(0);
    const log = [];
    const stop = effect(() => {
        const v = s.get();
        on_cleanup(() => log.push(`cleanup ${v}`));
        effect(() => on_cleanup(() => log.push(`child ${v}`)));
    });
    s.set(1);
    await settle();
    stop();
    assert_eq(log, ['child 0', 'cleanup 0', 'child 1', 'cleanup 1']);
});

test('a throwing derive keeps its last result', () => {
    const s = state(1);
    const d = derive(() => {
        if (s.get() > 1) throw new Error('expected in this test');
        return s.get();
    });
    assert_eq(d.get(), 1);
    s.set(2);
    assert_eq(d.get(), 1);
});

test('setting a signal in a derive is an error, and a Promise from one too', () => {
    const s = state(1);
    const t = state(0);
    const sets = derive(() => {
        t.set(s.get());
        return 'set';
    });
    const promises = derive(() => Promise.resolve(s.get()));
    assert_eq(sets.get(), null, 'the set threw, so no result');
    assert_eq(t.peek(), 0);
    assert_eq(promises.get(), null);
});

test('an effect that keeps setting what it reads is stopped', async () => {
    const s = state(0);
    effect(() => s.set(s.get() + 1));
    flush();
    const stopped_at = s.peek();
    s.set(0);
    await settle();
    assert_eq(stopped_at <= 102, true, `stopped (at ${stopped_at})`);
    assert_eq(s.peek(), 0, 'stopped for good');
});

test('an effect stops with its owner', async () => {
    const s = state(0);
    let runs = 0;
    const parent = effect(() => {
        effect(() => {
            s.get();
            runs++;
        });
    });
    parent();
    s.set(1);
    await settle();
    assert_eq(runs, 1);
});

await run();
