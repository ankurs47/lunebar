// Actions (api.md, "Actions"): `bar.action(fn)`, a callable with `.running` and `.error`.
import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { action, sleep } from 'lunebar';
import { assert_eq, deferred, run, settle, test, thrown } from '../harness.js';

test('running goes true for the run, then false; the result resolves', async () => {
    const gate = deferred();
    const act = action(function* (/** @type {number} */ n) {
        yield gate.promise;
        return n * 2;
    });
    assert_eq(act.running.peek(), false);
    const result = act(4);
    assert_eq(act.running.peek(), true);
    gate.resolve(undefined);
    assert_eq(await result, 8);
    assert_eq([act.running.peek(), act.error.peek()], [false, null]);
});

test('a failure sets error, and the call resolves undefined', async () => {
    const act = action(async () => {
        throw new Error('nope');
    });
    assert_eq(await act(), undefined);
    assert_eq(act.error.peek()?.message, 'nope');
});

test('a call while running is ignored and resolves undefined at once', async () => {
    const gate = deferred();
    let runs = 0;
    const act = action(function* () {
        runs++;
        yield gate.promise;
        return 'done';
    });
    const first = act();
    assert_eq(await act(), undefined);
    gate.resolve(undefined);
    assert_eq([await first, runs], ['done', 1]);
});

test('the next call clears error', async () => {
    let fail = true;
    const act = action(() => {
        if (fail) throw new Error('nope');
        return 1;
    });
    await act();
    assert_eq(act.error.peek() !== null, true);
    fail = false;
    const result = act();
    assert_eq(act.error.peek(), null, 'cleared as it starts');
    assert_eq(await result, 1);
});

test("disposing the action's owner aborts its run, without an error", async () => {
    const owner = new Owner(current_owner());
    let ended = false;
    const act = owner.run(() =>
        action(function* () {
            try {
                yield sleep(1000);
            } finally {
                ended = true;
            }
        }),
    );
    const result = act();
    owner.dispose();
    assert_eq(await result, undefined);
    assert_eq([ended, act.running.peek(), act.error.peek()], [true, false, null]);
    assert_eq(await act(), undefined, 'a call after its owner went does nothing');
});

test('cancel aborts the run going on, without an error; the action runs again after', async () => {
    let ended = false;
    const act = action(function* () {
        try {
            yield sleep(1000);
        } finally {
            ended = true;
        }
        return 'slept';
    });
    act.cancel(); // nothing running: nothing happens
    const result = act();
    act.cancel();
    assert_eq(await result, undefined);
    assert_eq([ended, act.running.peek(), act.error.peek()], [true, false, null]);
    const second = act();
    assert_eq(act.running.peek(), true, 'it runs again after a cancel');
    act.cancel();
    await second;
});

test("a run belongs to the action's owner, not the caller's", async () => {
    const maker = new Owner(current_owner());
    const caller = new Owner(current_owner());
    const act = maker.run(() => action(() => sleep('20ms')));
    const result = caller.run(() => act());
    caller.dispose();
    await result;
    assert_eq(act.error.peek(), null, 'the caller going did not abort it');
    maker.dispose();
});

test('a freed action is collected', async () => {
    /** @type {WeakRef<object>[]} */
    const refs = [];
    const owner = new Owner(current_owner());
    owner.run(() => {
        const act = action(() => sleep('1ms'));
        act();
        refs.push(new WeakRef(act));
    });
    await sleep('10ms');
    owner.dispose();
    await settle();
    host.gc();
    assert_eq(refs[0].deref(), undefined);
});

test('the function is checked at the call', () => {
    // @ts-expect-error: the wrong argument under test
    assert_eq(thrown(() => action('ls')).message.startsWith('bar.action:'), true);
});

test('a call right after cancel starts a new run', async () => {
    let starts = 0;
    const act = action(function* () {
        starts++;
        yield sleep(1000);
    });
    const first = act();
    act.cancel();
    const second = act();
    assert_eq(starts, 2, 'the cancelled run no longer blocks a new one');
    act.cancel();
    await Promise.all([first, second]);
    assert_eq(act.running.peek(), false);
});

await run();
