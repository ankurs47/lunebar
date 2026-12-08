// Commands as data (api.md, "Processes, sockets and files"; #178): bar.exec, bar.poll over a
// command, bar.follow, and the named parsers.
import { host } from 'lunebar:/lunebar/host.js';
import { Owner } from 'lunebar:/lunebar/owner.js';
import { parser } from 'lunebar:/lunebar/parse.js';
import { frames } from 'lunebar:/lunebar/report.js';
import { effect, exec, follow, poll } from 'lunebar';
import { assert_eq, run, settle, test, wait } from './harness.js';

/** @param {Promise<unknown>} promise */
async function rejection(promise) {
    try {
        await promise;
    } catch (e) {
        return /** @type {Error} */ (e);
    }
    throw new Error('expected a rejection');
}

/**
 * Resolves once `done()` holds; rejects after `ms`.
 *
 * @param {() => boolean} done
 * @param {number} [ms]
 */
async function until(done, ms = 2000) {
    const deadline = Date.now() + ms;
    while (!done()) {
        if (Date.now() > deadline) throw new Error('timed out');
        await wait(5);
    }
}

test('exec resolves with stdout and the status', async () => {
    const r = await exec(['sh', '-c', 'printf "a\\nb\\r\\n"; printf c; echo oops >&2']);
    assert_eq([r.stdout, r.status], ['a\nb\nc', 0]);
    assert_eq((await exec(['true'])).stdout, '');
});

test('exec rejects a non-zero status unless check is false', async () => {
    const e = await rejection(exec(['sh', '-c', 'exit 3']));
    assert_eq([e.name, e.message], ['ExecError', 'exec sh: exited with status 3']);
    assert_eq((await exec(['sh', '-c', 'exit 3'], { check: false })).status, 3);
});

test('exec times out, and ends with its owner', async () => {
    const slow = await rejection(exec(['sleep', '5'], { timeout: '50ms' }));
    assert_eq(slow.message, 'exec sleep: timed out after 0.05 s');
    const owner = new Owner();
    const pending = owner.run(() => exec(['sleep', '5']));
    owner.dispose();
    assert_eq((await rejection(pending)).name, 'AbortError');
});

test('exec picks from JSON output', async () => {
    const r = await exec(['echo', '{"items": [1, 2, 3]}'], { pick: '.items | length' });
    assert_eq(r.picked, 3);
});

test("exec's pick error points at the calling line", async () => {
    const call = exec(['echo', '[]'], { pick: '[.[] | ' });
    const line = frames(new Error().stack)[0].line - 1;
    const e = /** @type {Error & { fileName: string, lineNumber: number }} */ (
        await rejection(call)
    );
    assert_eq(e.name, 'PickError');
    assert_eq([e.fileName.endsWith('tests/js/commands.js'), e.lineNumber], [true, line]);
});

test('the named parsers', () => {
    assert_eq(parser('json', 't')('{"a": 1}'), { a: 1 });
    assert_eq(parser('lines', 't')('a\n\nb'), ['a', 'b']);
    assert_eq(parser('number', 't')(' 42\n'), 42);
    assert_eq(parser(undefined, 't')('x'), 'x');
    let message = '';
    try {
        parser(/** @type {any} */ ('yaml'), 'bar.follow');
    } catch (e) {
        message = /** @type {Error} */ (e).message;
    }
    assert_eq(
        message,
        `bar.follow: parse: expected 'json', 'lines', 'number', 'text' or a function, got the string "yaml"`,
    );
});

test('a poll runs a command and parses its output', async () => {
    const owner = new Owner();
    const n = poll(10, ['echo', '7'], { parse: 'number', init: 0 });
    const picked = poll(10, ['echo', '{"v": "x"}'], { pick: '.v' });
    owner.run(() => effect(() => [n.get(), picked.get()]));
    await until(() => n.peek() === 7 && picked.peek() === 'x');
    owner.dispose();
});

test('follow runs only while read; its value is the latest line, parsed', async () => {
    const owner = new Owner();
    const marker = `${host.temp_dir()}/follow-started`;
    const latest = follow(['sh', '-c', `touch ${marker}; echo '{"n": 1}'; echo '{"n": 2}'; cat`], {
        parse: 'json',
    });
    await wait(50);
    assert_eq(host.file_exists(marker), false, 'not started while unread');
    owner.run(() => effect(() => latest.get()));
    await until(() => latest.peek()?.n === 2);
    owner.dispose();
    await settle();
    assert_eq(host.file_exists(marker), true);
});

await run();
