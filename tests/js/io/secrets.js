// bar.secret (api.md, "Secrets"). Tests run without a keyring, so secrets come from the config
// folder's secrets/ (here tests/js/secrets/, which has none); the file cases are Rust units, since
// git keeps no file modes.
import { callback_count, host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { secret } from 'lunebar';
import { assert_eq, rejection, run, settle, test, thrown } from '../harness.js';

test('a secret set nowhere resolves null', async () => {
    assert_eq(await secret('no_such_secret'), null);
});

test('a name that is not one path component throws', () => {
    for (const name of ['', '.', '..', '../harness.js', 'a/b', 7]) {
        const { message } = thrown(() => secret(/** @type {any} */ (name)));
        assert_eq(
            message.startsWith("bar.secret: expected a name such as 'gh_token'"),
            true,
            message,
        );
    }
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
