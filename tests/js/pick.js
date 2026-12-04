// pick (#117): jq reductions on the thread pool, as the I/O wrappers see them.
import GLib from 'gi://GLib';
import { Owner } from 'resource:///dev/lunebar/js/lunebar/owner.js';
import { reduce } from 'resource:///dev/lunebar/js/lunebar/pick.js';
import { assert_eq, run, test } from './harness.js';
// Loads the API, which turns Vala async methods into Promises; this test is the first to call one.
import 'lunebar';

/** @param {Promise<unknown>} promise */
async function rejection(promise) {
    try {
        await promise;
    } catch (e) {
        return /** @type {Error} */ (e);
    }
    throw new Error('expected a rejection');
}

test('reduces a payload to a parsed value', async () => {
    const rows = JSON.stringify([
        { id: 1, name: 'a', extra: true },
        { id: 2, name: 'b' },
    ]);
    assert_eq(
        JSON.stringify(await reduce('[.[] | { id, name }]', rows)),
        '[{"id":1,"name":"a"},{"id":2,"name":"b"}]',
    );
    const bytes = new GLib.Bytes(new TextEncoder().encode('{"n":41}'));
    assert_eq(await reduce('.n + 1', bytes), 42, 'from GLib.Bytes');
});

test('a program that does not compile points at the calling line', async () => {
    const line = new Error().lineNumber + 1;
    const e = await rejection(reduce('[.[] | ', '[]'));
    assert_eq(e.name, 'PickError');
    assert_eq(e.message.startsWith('pick: jq: error: syntax error'), true, e.message);
    assert_eq(e.fileName.endsWith('tests/js/pick.js'), true, e.fileName);
    assert_eq(e.lineNumber, line, 'line');
});

test('run errors and output counts reject with jq’s message', async () => {
    assert_eq((await rejection(reduce('error("bad")', '{}'))).message, 'pick: bad');
    assert_eq(
        (await rejection(reduce('.[]', '[1,2]'))).message.includes('wrap the program in [ ]'),
        true,
    );
    assert_eq((await rejection(reduce('.', 'nope'))).message.startsWith('pick: not JSON'), true);
});

test('a reduction ends with its owner', async () => {
    const owner = new Owner(null);
    const call = owner.run(() => reduce('.', '{}'));
    owner.dispose();
    assert_eq((await rejection(call)).name, 'AbortError');
});

await run();
