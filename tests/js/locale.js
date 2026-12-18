// The shared `locale` query (builtins.md): asked once and kept, and not cancelled when the caller
// that asked goes away before it answers.
import { locale_query } from 'lunebar:/lunebar/builtins/locale.js';
import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
import { assert_eq, run, settle, test, until } from './harness.js';

/** @param {string} stdout */
const charmap = (stdout) => stdout.trim() || undefined;

test('the answer is shared, and the query asked once', async () => {
    const query = { args: ['charmap'], parse: charmap, what: 'test: charmap', init: 'none' };
    const a = locale_query(query);
    assert_eq(locale_query(query) === a, true);
    await until(() => a.peek() !== 'none');
});

test("a caller's owner going away before the answer doesn't cancel the query", async () => {
    const query = {
        args: ['-k', 'LC_CTYPE'],
        parse: (/** @type {string} */ s) => s.trim() || undefined,
        what: 'test: ctype',
        init: '',
    };
    const owner = new Owner(current_owner());
    const value = owner.run(() => locale_query(query));
    owner.dispose();
    await until(() => value.peek() !== '');
});

await run();
