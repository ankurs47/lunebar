// State, derive, effect and the flush (api.md, "Reactivity").

import { host } from 'lunebar:/lunebar/core/host.js';
import { flush } from 'lunebar:/lunebar/reactive/effect.js';
import { is_writable, read_only, WritableView } from 'lunebar:/lunebar/reactive/signal.js';
import { derive, effect, history, on_cleanup, source, state } from 'lunebar';
import { assert_eq, run, settle, test } from '../harness.js';

test('set changes the value at once', () => {
    const s = state(1);
    s.set(2);
    assert_eq(s.get(), 2);
    s.update((x) => x + 1);
    assert_eq(s.peek(), 3);
});

test('a writable view sets through its write; only writable signals pass is_writable', async () => {
    const source_state = state(false);
    /** @type {boolean[]} */
    const asked = [];
    const view = new WritableView(source_state, (v) => asked.push(v));
    view.set(true);
    view.toggle();
    view.update((v) => !v);
    assert_eq(asked, [true, true, true], 'the value moves only when the source does');
    source_state.set(true);
    assert_eq(view.peek(), true);
    assert_eq([state(1), view].map(is_writable), [true, true]);
    assert_eq(
        [derive(() => 1), read_only(source_state), source_state.map((v) => v)].map(is_writable),
        [false, false, false],
    );
    assert_eq(read_only(source_state).peek(), true);
});

test('effects run now, then once per flush however many sets', async () => {
    const a = state(1);
    const b = state(10);
    /** @type {number[]} */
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

test('a derive is lazy, and cached while subscribed', async () => {
    const s = state(2);
    let computed = 0;
    const d = derive(() => {
        computed++;
        return s.get() * 2;
    });
    assert_eq(computed, 0, 'before a read');
    assert_eq(d.peek(), 4, 'unsubscribed');
    s.set(3);
    assert_eq(d.peek(), 6, 'unsubscribed, read after a set');
    effect(() => d.get());
    effect(() => d.get());
    const before = computed;
    s.set(4);
    await settle();
    assert_eq([d.peek(), computed - before], [8, 2], 'once for both readers, once for the peek');
});

test('a derive read untracked first still tracks once an effect reads it', async () => {
    const s = state(1);
    const d = derive(() => s.get() * 10);
    assert_eq([d.peek(), d.get()], [10, 10], 'read outside any computation');
    /** @type {number[]} */
    const seen = [];
    effect(() => seen.push(d.get()));
    s.set(2);
    flush();
    s.set(3);
    flush();
    assert_eq(seen, [10, 20, 30]);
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
    /** @type {number[][]} */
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
    /** @type {string[]} */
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

test('setting a signal in a derive is an error', () => {
    const s = state(1);
    const t = state(0);
    const sets = derive(() => {
        t.set(s.get());
        return 'set';
    });
    assert_eq(sets.get(), undefined, 'the set threw, so no result');
    assert_eq(t.peek(), 0);
});

test('setting a signal in an effect is an error before a yield, and fine after one', async () => {
    const s = state(1);
    const t = state(0);
    effect(() => t.set(s.get()));
    assert_eq(t.peek(), 0, 'the set threw');
    effect(function* () {
        const v = s.get();
        yield Promise.resolve();
        t.set(v);
    });
    await settle();
    assert_eq(t.peek(), 1, 'after a yield');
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

test('a history records every value a source publishes, repeats included', () => {
    /** @type {(v: number) => void} */
    let publish = () => {};
    const s = source(
        (set) => {
            publish = set;
        },
        { init: 0 },
    );
    const last = history(s, 5);
    effect(() => last.get());
    publish(0);
    flush();
    publish(0);
    flush();
    publish(1);
    flush();
    assert_eq(last.peek(), [0, 0, 0, 1]);
});

test('a history of a plain signal records only changes', () => {
    const a = state(0);
    const last = history(a, 5);
    effect(() => last.get());
    a.set(0);
    flush();
    a.set(1);
    flush();
    a.set(1);
    flush();
    assert_eq(last.peek(), [0, 1]);
});

test('a history and the source it samples are freed with their readers', async () => {
    /** @type {WeakRef<object>[]} */
    const refs = [];
    (() => {
        const s = source(() => {}, { init: 0 });
        const last = history(s, 3);
        const stop = effect(() => last.get());
        stop();
        refs.push(new WeakRef(last), new WeakRef(s));
    })();
    await settle();
    host.gc();
    assert_eq(
        refs.map((r) => r.deref() === undefined),
        [true, true],
    );
});

test('what a flush sets is run in the same flush', () => {
    const a = state(1);
    const last = history(a, 2);
    /** @type {unknown[]} */
    const seen = [];
    effect(() => seen.push(last.get()));
    a.set(2);
    flush();
    assert_eq(seen.at(-1), [1, 2]);
});

test('a derive read again after its subscriber went sees later sets', async () => {
    const s = state(1);
    const d = s.map((x) => x * 10);
    const stop = effect(() => d.get());
    stop();
    s.set(2);
    assert_eq(d.peek(), 20, 'unsubscribed');
    /** @type {unknown[]} */
    const seen = [];
    effect(() => seen.push(d.get()));
    s.set(3);
    await settle();
    assert_eq(seen, [20, 30], 'subscribed again');
});

test('unread derives and stopped effects are freed', async () => {
    const s = state(1);
    /** @type {WeakRef<object>[]} */
    const refs = [];
    (() => {
        const d = derive(() => s.get() + 1);
        d.get();
        const read = derive(() => s.get() + 2);
        const stop = effect(() => read.get());
        stop();
        refs.push(new WeakRef(d), new WeakRef(read));
    })();
    await settle();
    host.gc();
    assert_eq(
        refs.map((r) => r.deref() === undefined),
        [true, true],
    );
});

test('writable and read-only views are freed with their last reference', async () => {
    const s = state(1);
    /** @type {WeakRef<object>[]} */
    const refs = [];
    (() => {
        const view = new WritableView(s, () => {});
        const read = read_only(s);
        view.get();
        read.get();
        const stop = effect(() => view.get() + read.get());
        stop();
        refs.push(new WeakRef(view), new WeakRef(read));
    })();
    await settle();
    host.gc();
    assert_eq(
        refs.map((r) => r.deref() === undefined),
        [true, true],
    );
});

// Checked by tsc: the value type flows through state, derive, map and choose.
test('signals carry their value type', () => {
    const count = state(1);
    /** @type {number} */
    const n = count.get();
    /** @type {string} */
    const text = count.map((c) => c.toFixed(0)).get();
    /** @type {boolean} */
    const big = derive(() => count.get() > 1).peek();
    /** @type {'a' | 'b'} */
    const chosen = count.choose(/** @type {const} */ ('a'), /** @type {const} */ ('b')).get();
    /** @type {number[]} */
    const last = history(count, 3).peek();
    /** @type {string} */
    const sourced = source((/** @type {(v: string) => void} */ set) => set('x'), {
        init: '',
    }).peek();
    // @ts-expect-error: a State<number> takes numbers
    count.set('2');
    assert_eq([last, sourced], [[], '']);
    assert_eq([n, text, big, chosen], [1, '1', false, 'a']);
});

await run();
