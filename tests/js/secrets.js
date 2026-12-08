// bar.secret (api.md, "Secrets"). Tests run without a keyring, so secrets come from the config
// folder's secrets/ (here tests/js/secrets/, which has none); the file cases are Rust units, since
// git keeps no file modes.
import { callback_count, host } from 'lunebar:/lunebar/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
import { secret } from 'lunebar';
import { assert_eq, run, settle, test } from './harness.js';

/** @param {Promise<unknown>} promise */
async function rejection(promise) {
    try {
        await promise;
    } catch (e) {
        return /** @type {any} */ (e);
    }
    throw new Error('expected a rejection');
}

test('a missing secret rejects, naming where it looked', async () => {
    const e = await rejection(secret('no_such_secret'));
    assert_eq(e.message.includes('"no_such_secret"'), true, e.message);
    assert_eq(e.message.includes('tests/js/secrets/no_such_secret'), true, e.message);
});

test('a name with a folder in it rejects', async () => {
    const e = await rejection(secret('../harness.js'));
    assert_eq(e.message.includes('bad name'), true, e.message);
});

test('a name that is not a string rejects', async () => {
    const e = await rejection(secret(/** @type {any} */ (7)));
    assert_eq(e.message, 'secret: the name as a string');
});

test('disposing the owner rejects with AbortError and frees the call', async () => {
    const callbacks = callback_count();
    const owner = new Owner(current_owner());
    const pending = owner.run(() => secret('no_such_secret'));
    owner.dispose();
    assert_eq((await rejection(pending)).name, 'AbortError');
    await settle();
    assert_eq(callback_count(), callbacks, 'callbacks');
    assert_eq(host.handle_counts().tasks ?? 0, 0, 'tasks');
});

await run();
