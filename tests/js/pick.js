// pick (#117): jq reductions on the thread pool, as the I/O wrappers see them.
import { Owner } from 'lunebar:/lunebar/owner.js';
import { reduce } from 'lunebar:/lunebar/pick.js';
import { frames } from 'lunebar:/lunebar/report.js';
import { assert_eq, run, test } from './harness.js';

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
    assert_eq(await reduce('.n + 1', '{"n":41}'), 42);
});

test('a program that does not compile points at the calling line', async () => {
    const call = reduce('[.[] | ', '[]');
    const line = frames(new Error().stack)[0].line - 1;
    const e = /** @type {Error & { fileName: string, lineNumber: number }} */ (
        await rejection(call)
    );
    assert_eq(e.name, 'PickError');
    assert_eq(e.message.startsWith('pick: syntax error'), true, e.message);
    assert_eq(e.fileName.endsWith('tests/js/pick.js'), true, e.fileName);
    assert_eq(e.lineNumber, line, 'line');
});

test('a reduction ends with the owner it is given, not the current one', async () => {
    const owner = new Owner();
    owner.dispose();
    const e = await rejection(reduce('.', '{}', { owner, site: new Error() }));
    assert_eq(e.name, 'AbortError');
});

test('run errors and output counts reject with jq’s message', async () => {
    assert_eq((await rejection(reduce('error("bad")', '{}'))).message, 'pick: bad');
    assert_eq((await rejection(reduce('.[]', '[1,2]'))).message.includes('wrap it in [ ]'), true);
    assert_eq((await rejection(reduce('.', 'nope'))).message.startsWith('pick: not JSON'), true);
});

test('a reduction ends with its owner', async () => {
    const owner = new Owner(null);
    const call = owner.run(() => reduce('.', '{}'));
    owner.dispose();
    assert_eq((await rejection(call)).name, 'AbortError');
});

await run();
