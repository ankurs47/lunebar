// Pending (api.md, "Pending"): a signal without a value yet. A read inside a computation waits,
// quietly; outside one it is undefined. Widget cases are in pending_widgets.js.
import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { derive, effect, poll, source, state } from 'lunebar';
import { assert_eq, run, settle, test } from '../harness.js';

/**
 * What is logged while `fn` runs, as `[level, message]`.
 *
 * @param {() => unknown} fn
 */
async function logged(fn) {
    /** @type {[string, string][]} */
    const seen = [];
    const log = host.log;
    host.log = (level, source, target, file, line, message) => {
        seen.push([level, message]);
        log(level, source, target, file, line, message);
    };
    try {
        await fn();
    } finally {
        host.log = log;
    }
    return seen;
}

test('a derive of a pending state waits, quietly, then runs', async () => {
    const seen = await logged(async () => {
        const s = state();
        let calls = 0;
        const d = derive(() => {
            calls++;
            return s.get() * 2;
        });
        /** @type {number[]} */
        const values = [];
        const stop = effect(() => {
            values.push(d.get());
        });
        assert_eq([calls, values, d.pending.get()], [1, [], true]);
        s.set(2);
        await settle();
        assert_eq([values, d.pending.get()], [[4], false]);
        stop();
    });
    assert_eq(seen, [], 'nothing logged');
});

test('map never calls its function without a value', () => {
    const s = state();
    /** @type {unknown[]} */
    const given = [];
    const m = s.map((v) => given.push(v));
    m.get();
    assert_eq([given, m.pending.get()], [[], true]);
    s.set(1);
    m.get();
    assert_eq(given, [1]);
});

test('outside a computation, get and peek give undefined', () => {
    const s = state();
    const d = derive(() => s.get());
    assert_eq([s.get(), s.peek(), d.get(), d.peek()], [undefined, undefined, undefined, undefined]);
    assert_eq(
        [s.pending.get(), s.pending.pending.get()],
        [true, false],
        '.pending is never pending',
    );
});

test('a state with init, or set to undefined, is not pending', () => {
    const given = state(0);
    const unset = state();
    unset.set(undefined);
    assert_eq([given.pending.get(), unset.pending.get()], [false, false]);
});

test('a derive that switches to a pending signal is pending again, holding no value', async () => {
    const which = state('a');
    const a = state(1);
    const b = state();
    const d = derive(() => (which.get() === 'a' ? a : b).get());
    /** @type {unknown[]} */
    const values = [];
    const stop = effect(() => {
        values.push(d.pending.get() ? 'pending' : d.get());
    });
    which.set('b');
    await settle();
    assert_eq([values, d.peek()], [[1, 'pending'], undefined]);
    b.set(2);
    await settle();
    assert_eq(values, [1, 'pending', 2]);
    stop();
});

test('an effect that reads a pending signal before a yield re-runs when it arrives', async () => {
    const s = state();
    /** @type {unknown[]} */
    const seen = [];
    const stop = effect(function* () {
        const v = s.get();
        yield Promise.resolve();
        seen.push(v);
    });
    await settle();
    assert_eq(seen, []);
    s.set('x');
    await settle();
    assert_eq(seen, ['x']);
    stop();
});

test('a source without init is pending until its first set', async () => {
    /** @type {(v: number) => void} */
    let set = () => {};
    const s = source((given) => {
        set = given;
    });
    const stop = effect(() => s.pending.get());
    assert_eq(s.pending.peek(), true);
    set(1);
    assert_eq([s.pending.peek(), s.peek()], [false, 1]);
    stop();
});

test('a poll whose first run fails stays pending, with its error', async () => {
    let fail = true;
    const p = poll(60, () => {
        if (fail) throw new Error('expected in this test');
        return 'up';
    });
    const stop = effect(() => p.pending.get());
    await settle();
    assert_eq([p.pending.peek(), p.error.peek()?.message], [true, 'expected in this test']);
    fail = false;
    p.refresh();
    await settle();
    assert_eq([p.pending.peek(), p.peek(), p.error.peek()], [false, 'up', null]);
    stop();
});

test('ready() waits for a pending signal', async () => {
    const s = state();
    const ready = s.ready();
    s.set(3);
    assert_eq(await ready, 3);
    assert_eq(await state(1).ready(), 1);
});

test('a pending derive and its .pending are freed with their owner', async () => {
    const s = state();
    /** @type {WeakRef<object>[]} */
    const refs = [];
    const owner = new Owner(current_owner());
    owner.run(() => {
        const d = derive(() => s.get());
        const flag = d.pending;
        effect(() => [d.get(), flag.get()]);
        refs.push(new WeakRef(d), new WeakRef(flag));
    });
    owner.dispose();
    await settle();
    host.gc();
    assert_eq(
        refs.map((r) => r.deref() === undefined),
        [true, true],
    );
});

await run();
