// watch.file (api.md, "Processes, sockets and files"): a file's contents as a signal, read on the
// thread pool and again after each save.
import { host } from 'lunebar:/lunebar/core/host.js';
import { effect, read, watch } from 'lunebar';
import { assert_eq, run, test, thrown, wait } from '../harness.js';

const dir = host.temp_dir();
// FileWatch settles a save for 80 ms before reporting it; the read follows on the pool.
const SAVED_MS = 200;

/**
 * @param {string} name
 * @param {string} text
 */
function write(name, text) {
    host.write_file(`${dir}/${name}`, text);
}

/**
 * Reads `signal` in an effect until the test's owner goes.
 *
 * @param {import('lunebar:/lunebar/reactive/signal.js').Signal} signal
 */
async function observe(signal) {
    effect(() => signal.get());
    await wait(SAVED_MS);
}

test('text, re-read after each save', async () => {
    write('a.txt', 'one');
    const text = watch.file(`${dir}/a.txt`);
    await observe(text);
    assert_eq(text.peek(), 'one');
    write('a.txt', 'two');
    await wait(SAVED_MS);
    assert_eq(text.peek(), 'two');
});

test('null while missing; read once it is created', async () => {
    const text = watch.file(`${dir}/later.txt`);
    await observe(text);
    assert_eq(text.peek(), null);
    write('later.txt', 'here');
    await wait(SAVED_MS);
    assert_eq(text.peek(), 'here');
    host.remove_file(`${dir}/later.txt`);
    await wait(SAVED_MS);
    assert_eq(text.peek(), null, 'deleted');
});

test('lines and json', async () => {
    write('l.txt', 'a\nb\n');
    write('j.json', '{"n": 1, "rest": [1, 2, 3]}');
    write('empty.txt', '');
    const lines = watch.file(`${dir}/l.txt`, { format: 'lines' });
    const json = watch.file(`${dir}/j.json`, { format: 'json' });
    const empty = watch.file(`${dir}/empty.txt`, { format: 'lines' });
    await Promise.all([observe(lines), observe(json), observe(empty)]);
    assert_eq(lines.peek(), ['a', 'b']);
    assert_eq(json.peek(), { n: 1, rest: [1, 2, 3] });
    assert_eq(empty.peek(), []);
});

test('pick reduces each read on the pool', async () => {
    write('p.json', '{"items": [{"id": 1, "x": 0}, {"id": 2, "x": 0}]}');
    const ids = watch.file(`${dir}/p.json`, { format: 'json', pick: '[.items[].id]' });
    await observe(ids);
    assert_eq(ids.peek(), [1, 2]);
});

test('a read that fails keeps the last value', async () => {
    write('bad.json', '{"ok": true}');
    const json = watch.file(`${dir}/bad.json`, { format: 'json' });
    await observe(json);
    write('bad.json', '{ not json');
    await wait(SAVED_MS);
    assert_eq(json.peek(), { ok: true });
});

test('read: the contents once, in the same formats; null when missing', async () => {
    write('once.txt', 'a\nb\n');
    assert_eq(await read(`${dir}/once.txt`), 'a\nb\n');
    assert_eq(await read(`${dir}/once.txt`, { format: 'lines' }), ['a', 'b']);
    write('once.json', '{"items": [{"id": 1}, {"id": 2}]}');
    assert_eq(await read(`${dir}/once.json`, { format: 'json', pick: '[.items[].id]' }), [1, 2]);
    assert_eq(await read(`${dir}/none.txt`), null);
    const status = /** @type {string[]} */ (await read('/proc/self/status', { format: 'lines' }));
    assert_eq(status[0].startsWith('Name:'), true);
});

test('options are checked', () => {
    assert_eq(
        thrown(() => watch.file('x', { pick: '.' })).message,
        "bar.watch.file: pick needs format: 'json'",
    );
    assert_eq(
        thrown(() => read('x', { pick: '.' })).message,
        "bar.read: pick needs format: 'json'",
    );
    assert_eq(
        // @ts-expect-error: a wrong format, on purpose
        thrown(() => watch.file('x', { format: 'yaml' })).message,
        `bar.watch.file: 'format': expected one of 'text', 'lines', 'json', got the string "yaml"`,
    );
});

await run();
