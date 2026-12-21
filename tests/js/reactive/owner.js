// Owners (#90, #361): `race` ends a wait with its owner, `provide`/`context` pass values down the
// owner tree, and an owner made under a disposed one is dead on arrival.
import { AbortError } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { within } from 'lunebar:/lunebar/reactive/time.js';
import { effect, on_cleanup, source, state } from 'lunebar';
import { assert_eq, live, rejection, run, settle, test, wait } from '../harness.js';

test('race passes the promise through, and its failure', async () => {
    const owner = new Owner(current_owner());
    assert_eq(await owner.race(Promise.resolve('ok')), 'ok');
    const failed = new Error('no reply');
    assert_eq(await rejection(owner.race(Promise.reject(failed))), failed);
});

test('disposing the owner rejects a race with AbortError at once', async () => {
    const owner = new Owner(current_owner());
    const waiting = owner.race(new Promise(() => {}));
    const started = Date.now();
    owner.dispose();
    assert_eq((await rejection(waiting)) instanceof AbortError, true);
    assert_eq(Date.now() - started < 100, true, 'at once');
});

test('a race on a disposed owner rejects', async () => {
    const owner = new Owner(current_owner());
    owner.dispose();
    assert_eq((await rejection(owner.race(Promise.resolve()))) instanceof AbortError, true);
});

/**
 * Counts the cleanups registered on `owner` and not yet forgotten.
 *
 * @param {Owner} owner
 */
function count_registrations(owner) {
    const counter = { active: 0 };
    const register = owner.on_cleanup.bind(owner);
    owner.on_cleanup = (fn) => {
        counter.active++;
        const forget = register(fn);
        return () => {
            counter.active--;
            forget();
        };
    };
    return counter;
}

test('a finished race leaves nothing registered on its owner', async () => {
    const owner = new Owner(current_owner());
    const registered = count_registrations(owner);
    const pending = owner.race(Promise.resolve());
    assert_eq(registered.active, 1, 'registered while it waits');
    await pending;
    assert_eq(registered.active, 0);
});

test("an effect's next run aborts the races of the last one", async () => {
    const city = state('pune');
    /** @type {Promise<unknown>[]} */
    const races = [];
    effect(() => {
        city.get();
        const raced = current_owner().race(new Promise(() => {}));
        raced.catch(() => {});
        races.push(raced);
    });
    city.set('oslo');
    await settle();
    assert_eq(races.length, 2);
    assert_eq((await rejection(races[0])) instanceof AbortError, true);
});

test('an owner made under a disposed one is disposed and not tracked', async () => {
    const parent = new Owner(current_owner());
    parent.dispose();
    const child = new Owner(parent);
    assert_eq(child.disposed, true);
    let ran = false;
    child.on_cleanup(() => (ran = true));
    assert_eq(ran, true, 'cleanups run at once');
});

test('context is found on the nearest owner above, and not below', async () => {
    const key = Symbol('key');
    const top = new Owner(current_owner());
    const middle = new Owner(top);
    const leaf = new Owner(middle);
    top.provide(key, 'top');
    assert_eq([top.context(key), leaf.context(key)], ['top', 'top']);
    middle.provide(key, 'middle');
    assert_eq([top.context(key), leaf.context(key)], ['top', 'middle']);
    assert_eq(new Owner(null).context(key), undefined);
});

test('a source stops lingering when the owner it was made under goes', async () => {
    const owner = new Owner(current_owner());
    let stopped = 0;
    const s = owner.run(() =>
        source(
            (set) => {
                set(1);
                on_cleanup(() => stopped++);
            },
            { linger: 60 },
        ),
    );
    const timers = live('timers');
    const stop = effect(() => s.get());
    stop();
    assert_eq(stopped, 0, 'lingering');
    owner.dispose();
    assert_eq(stopped, 1, 'stopped with its owner, not 60 s later');
    await settle();
    assert_eq(live('timers'), timers, 'the linger timer is freed');
});

test('a source ignores a set from a run that was stopped', async () => {
    /** @type {((v: number) => void)[]} */
    const sets = [];
    const s = source((set) => void sets.push(set), { init: 0 });
    const stop = effect(() => s.get());
    stop();
    await settle();
    sets[0](5);
    assert_eq(s.peek(), 0);
});

test('ready ends with its owner', async () => {
    const owner = new Owner(current_owner());
    const s = source(() => {});
    const waiting = owner.run(() => s.ready());
    owner.dispose();
    assert_eq((await rejection(waiting)) instanceof AbortError, true);
});

test('clearing an owner forgets what it provided', async () => {
    const key = Symbol('key');
    const owner = new Owner(current_owner());
    owner.provide(key, 1);
    owner.clear();
    assert_eq(owner.context(key), undefined);
    await wait(1);
});

test('race and within make no cancel token, and a timeout releases the owner cleanup', async () => {
    const owner = new Owner(current_owner());
    const registered = count_registrations(owner);
    const tokens = live('tokens');
    await owner.race(Promise.resolve());
    const late = new Error('late');
    assert_eq(await rejection(within(new Promise(() => {}), 0.01, late, owner)), late);
    assert_eq(live('tokens'), tokens);
    assert_eq(registered.active, 0, 'neither a finished race nor a timeout leaves a cleanup');
});

test('ready on a source refuses a disposed owner without starting it', async () => {
    let started = 0;
    const s = source(() => void started++);
    const gone = new Owner(current_owner());
    gone.dispose();
    assert_eq((await rejection(gone.run(() => s.ready()))) instanceof AbortError, true);
    assert_eq(started, 0);
});

await run();
