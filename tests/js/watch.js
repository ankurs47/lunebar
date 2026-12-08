// watch.file (api.md, "Processes, sockets and files"): a file's contents as a signal, read on the
// thread pool and again after each save.
import { host } from 'lunebar:/lunebar/host.js';
import { effect, watch } from 'lunebar';
import { assert_eq, run, test, wait } from './harness.js';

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
 * @param {import('lunebar:/lunebar/signal.js').Signal} signal
 */
async function read(signal) {
    effect(() => signal.get());
    await wait(SAVED_MS);
}

test('text, re-read after each save', async () => {
    write('a.txt', 'one');
    const text = watch.file(`${dir}/a.txt`);
    await read(text);
    assert_eq(text.peek(), 'one');
    write('a.txt', 'two');
    await wait(SAVED_MS);
    assert_eq(text.peek(), 'two');
});

test('null while missing; read once it is created', async () => {
    const text = watch.file(`${dir}/later.txt`);
    await read(text);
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
    await Promise.all([read(lines), read(json), read(empty)]);
    assert_eq(lines.peek(), ['a', 'b']);
    assert_eq(json.peek(), { n: 1, rest: [1, 2, 3] });
    assert_eq(empty.peek(), []);
});

test('pick reduces each read on the pool', async () => {
    write('p.json', '{"items": [{"id": 1, "x": 0}, {"id": 2, "x": 0}]}');
    const ids = watch.file(`${dir}/p.json`, { format: 'json', pick: '[.items[].id]' });
    await read(ids);
    assert_eq(ids.peek(), [1, 2]);
});

test('a read that fails keeps the last value', async () => {
    write('bad.json', '{"ok": true}');
    const json = watch.file(`${dir}/bad.json`, { format: 'json' });
    await read(json);
    write('bad.json', '{ not json');
    await wait(SAVED_MS);
    assert_eq(json.peek(), { ok: true });
});

test('options are checked', () => {
    const message = (/** @type {() => unknown} */ fn) => {
        try {
            fn();
        } catch (e) {
            return /** @type {Error} */ (e).message;
        }
        return null;
    };
    assert_eq(
        message(() => watch.file('x', { pick: '.' })),
        "watch.file: pick needs format: 'json'",
    );
    assert_eq(
        // @ts-expect-error: a wrong format, on purpose
        message(() => watch.file('x', { format: 'yaml' })),
        `watch.file: format: expected one of 'text', 'lines', 'json', got the string "yaml"`,
    );
});

await run();
