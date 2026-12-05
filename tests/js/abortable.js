// Calls that end with their owner (#90): every host call that waits takes its owner's cancel
// token, and disposing the owner rejects it with an AbortError at once and cancels the host side.
import { abortable } from 'lunebar:/lunebar/abortable.js';
import { host, host_error } from 'lunebar:/lunebar/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
import { AbortError } from 'lunebar:/lunebar/task.js';
import { effect, state } from 'lunebar';
import { assert_eq, run, settle, test, wait } from './harness.js';

/** @param {Promise<unknown>} promise */
async function rejection(promise) {
    try {
        await promise;
    } catch (e) {
        return e;
    }
    return null;
}

/** How many cancel tokens are live: a freed (cancelled) token is gone. */
function live_tokens() {
    return host.handle_counts().tokens ?? 0;
}

test('a call resolves with its result, given its owner’s token', async () => {
    let given = 0;
    const value = await abortable((token) => {
        given = token;
        return Promise.resolve('ok');
    });
    assert_eq(value, 'ok');
    assert_eq(given > 0, true, 'a token');
});

test('disposing the owner rejects with AbortError at once and cancels the token', async () => {
    const owner = new Owner(current_owner());
    const call = abortable(() => new Promise(() => {}), owner);
    const before = live_tokens();
    const started = Date.now();
    owner.dispose();
    const error = await rejection(call);
    assert_eq(error instanceof AbortError, true, `AbortError (got ${error})`);
    assert_eq(live_tokens(), before - 1, 'the token is cancelled and freed');
    assert_eq(Date.now() - started < 100, true, 'at once');
});

test('the host’s cancellation becomes an AbortError; other errors pass through', async () => {
    const cancelled = host_error({ name: 'AbortError', message: 'cancelled' });
    assert_eq(
        (await rejection(abortable(() => Promise.reject(cancelled)))) instanceof AbortError,
        true,
    );
    const failed = new Error('bluetooth: pair: no reply');
    assert_eq(await rejection(abortable(() => Promise.reject(failed))), failed);
    const thrown = new Error('thrown');
    assert_eq(
        await rejection(
            abortable(() => {
                throw thrown;
            }),
        ),
        thrown,
    );
});

test('a disposed owner rejects without starting the call', async () => {
    const owner = new Owner(current_owner());
    owner.dispose();
    let started = false;
    const error = await rejection(
        abortable(() => {
            started = true;
            return Promise.resolve();
        }, owner),
    );
    assert_eq([error instanceof AbortError, started], [true, false]);
});

test("an effect's next run cancels the calls of the last one", async () => {
    const city = state('pune');
    /** @type {number[]} */
    const tokens = [];
    effect(() => {
        city.get();
        abortable((token) => {
            tokens.push(token);
            return new Promise(() => {});
        }).catch(() => {});
    });
    const live = live_tokens();
    city.set('oslo');
    await settle();
    assert_eq(tokens.length, 2);
    assert_eq(tokens[0] !== tokens[1], true, 'a fresh token for the new run');
    assert_eq(live_tokens(), live, 'the old one freed, the new one made');
});

test('calls after a yield are still owned by the run', async () => {
    const city = state('pune');
    /** @type {string[]} */
    const log = [];
    effect(function* () {
        const c = city.get();
        yield wait(1);
        try {
            yield abortable(() => new Promise(() => {}));
        } finally {
            log.push(`finally ${c}`);
        }
    });
    await wait(10);
    city.set('oslo');
    await settle();
    assert_eq(log, ['finally pune']);
});

await run();
