// Effects that wait: generators keep their owner across every yield and are cancelled with
// return(); async functions are accepted (api.md, "Reactivity").

import { AbortError } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner, root } from 'lunebar:/lunebar/reactive/owner.js';
import { invoke, run_task } from 'lunebar:/lunebar/reactive/task.js';
import { within } from 'lunebar:/lunebar/reactive/time.js';
import { effect, on_cleanup, state } from 'lunebar';
import { assert_eq, deferred, run, settle, test, test_owner, wait } from '../harness.js';

test('a generator keeps its owner across yields', async () => {
    /** @type {unknown[]} */
    const owners = [];
    effect(function* () {
        owners.push(current_owner());
        yield wait(5);
        owners.push(current_owner());
        yield Promise.resolve();
        owners.push(current_owner());
    });
    await wait(20);
    assert_eq(owners.length, 3);
    assert_eq(owners[1] === owners[0] && owners[2] === owners[0], true, 'same owner throughout');
});

test("other code doesn't see a task's owner", async () => {
    effect(function* () {
        yield wait(5);
    });
    await wait(10);
    assert_eq(current_owner() === root, true, 'the root, not the effect');
});

test('a dependency change cancels a waiting run: no more steps, finally runs', async () => {
    const city = state('pune');
    const gate = deferred();
    /** @type {string[]} */
    const log = [];
    effect(function* () {
        const c = city.get();
        try {
            log.push(`start ${c}`);
            yield c === 'pune' ? gate.promise : null;
            log.push(`done ${c}`);
        } finally {
            log.push(`finally ${c}`);
        }
    });
    city.set('oslo');
    await settle();
    gate.resolve(undefined);
    await settle();
    assert_eq(log, ['start pune', 'finally pune', 'start oslo', 'done oslo', 'finally oslo']);
});

test('only reads before the first yield are tracked', async () => {
    const before = state(0);
    const after = state(0);
    let runs = 0;
    effect(function* () {
        runs++;
        before.get();
        yield null;
        after.get();
    });
    await settle();
    after.set(1);
    await settle();
    assert_eq(runs, 1, 'a read after a yield');
    before.set(1);
    await settle();
    assert_eq(runs, 2);
});

test('cleanups registered after a yield run with the run', async () => {
    const s = state(0);
    /** @type {string[]} */
    const log = [];
    effect(function* () {
        const v = s.get();
        yield wait(1);
        on_cleanup(() => log.push(`cleanup ${v}`));
    });
    await wait(10);
    s.set(1);
    await settle();
    assert_eq(log, ['cleanup 0']);
});

test('a rejection is thrown into the generator', async () => {
    let caught = null;
    effect(function* () {
        try {
            yield Promise.reject(new Error('nope'));
        } catch (e) {
            caught = String(e);
        }
    });
    await settle();
    assert_eq(caught, 'Error: nope');
});

test('a task resolves with its return value, and rejects with AbortError when its owner goes', async () => {
    const owner = current_owner();
    const value = yield_value();
    assert_eq(await run_task(value, owner), 42);
    const gate = deferred();
    const task = run_task(
        (function* () {
            yield gate.promise;
        })(),
        owner,
    );
    owner.clear();
    let error = null;
    try {
        await task;
    } catch (e) {
        error = e;
    }
    assert_eq(error instanceof AbortError, true, 'AbortError');
});

/** @returns {Generator<Promise<number>, number, number>} */
function* yield_value() {
    const x = yield Promise.resolve(40);
    return x + 2;
}

test('async effects are accepted', async () => {
    const s = state(1);
    /** @type {unknown[]} */
    const seen = [];
    effect(async () => {
        const v = s.get();
        await wait(1);
        seen.push(v);
    });
    await wait(10);
    s.set(2);
    await wait(10);
    assert_eq(seen, [1, 2]);
});

test('within: the result in time, else the error given', async () => {
    const late = new Error('late');
    assert_eq(await within(Promise.resolve(1), 1, late), 1);
    const never = new Promise(() => {});
    assert_eq(await within(never, 0.02, late).catch((/** @type {Error} */ e) => e), late);
});

test('invoke: a value, a generator as a task, a throw as a rejection', async () => {
    const owner = new Owner(root);
    assert_eq(await invoke(owner, (/** @type {number} */ n) => n + 1, [1]), 2);
    /** @type {unknown[]} */
    const owners = [];
    const result = await invoke(owner, function* () {
        owners.push(current_owner());
        yield Promise.resolve();
        owners.push(current_owner());
        return 'done';
    });
    assert_eq([result, owners[0] === owner, owners[1] === owner], ['done', true, true]);
    const error = await invoke(owner, () => {
        throw new Error('boom');
    }).catch((/** @type {Error} */ e) => e.message);
    assert_eq(error, 'boom');
    owner.dispose();
});

// What a test builds after its first await hangs off test_owner(), so it goes with the test;
// current_owner() there is the root, which keeps it open until the process exits (#319).
test('test_owner: still the test’s after an await, where current_owner is lost', async () => {
    const owner = test_owner();
    assert_eq(current_owner() === owner, true);
    await wait(0);
    assert_eq([test_owner() === owner, current_owner() === owner], [true, false]);
});

await run();
