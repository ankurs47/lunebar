// Commands as data (api.md, "Processes, sockets and files"; #178): bar.exec, bar.poll over a
// command, bar.follow, and the named parsers.
import { host } from 'lunebar:/lunebar/core/host.js';
import { frames } from 'lunebar:/lunebar/core/report.js';
import { Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { parser } from 'lunebar:/lunebar/validate/parse.js';
import { ExecError, effect, exec, follow, poll } from 'lunebar';
import { assert_eq, rejection, run, settle, test, thrown, until, wait } from '../harness.js';

/** @param {Promise<unknown>} call */
async function exec_error(call) {
    const e = await rejection(call);
    if (!(e instanceof ExecError)) throw new Error(`expected an ExecError, got ${e}`);
    return e;
}

test('exec resolves with stdout and the status', async () => {
    const r = await exec(['sh', '-c', 'printf "a\\nb\\r\\n"; printf c; echo oops >&2']);
    assert_eq([r.stdout, r.status], ['a\nb\nc', 0]);
    assert_eq((await exec(['true'])).stdout, '');
});

test("exec's program reads no input: stdin is empty, not left open", async () => {
    // A program that reads stdin when it isn't a terminal (slurp, cat) would wait forever.
    const r = await exec(['sh', '-c', 'cat; echo done'], { timeout: 2 });
    assert_eq(r.stdout, 'done');
});

test('exec rejects a non-zero status unless check is false', async () => {
    const e = await rejection(exec(['sh', '-c', 'exit 3']));
    assert_eq([e.name, e.message], ['ExecError', 'exec sh: exited with status 3']);
    assert_eq((await exec(['sh', '-c', 'exit 3'], { check: false })).status, 3);
});

test("ExecError holds stderr's end, and its last line is the reason", async () => {
    const e = await exec_error(exec(['sh', '-c', 'echo one >&2; echo two >&2; exit 1']));
    assert_eq([e.result.stderr, e.reason], ['one\ntwo', 'two']);
    const quiet = await exec_error(exec(['sh', '-c', 'exit 2']));
    assert_eq(quiet.reason, 'Exited with status 2');
    assert_eq((await exec(['sh', '-c', 'echo x >&2'])).stderr, 'x');
});

test('a missing program rejects with status 127', async () => {
    const e = await exec_error(exec(['lunebar-no-such-program']));
    assert_eq(e.result.status, 127);
    assert_eq(e.reason, 'lunebar-no-such-program: not found');
    const r = await exec(['lunebar-no-such-program'], { check: false });
    assert_eq(r.status, 127);
});

test('exec times out, and ends with its owner', async () => {
    const slow = await rejection(exec(['sleep', '5'], { timeout: '50ms' }));
    assert_eq(slow.message, 'exec sleep: timed out after 0.05 s');
    const owner = new Owner();
    const pending = owner.run(() => exec(['sleep', '5']));
    await settle();
    owner.dispose();
    assert_eq((await rejection(pending)).name, 'AbortError');
    await settle();
    assert_eq(host.handle_counts().timers ?? 0, 0, 'its timeout timer is freed with it');
});

test('exec picks from JSON output', async () => {
    const r = await exec(['echo', '{"items": [1, 2, 3]}'], { pick: '.items | length' });
    assert_eq(r.picked, 3);
});

test('exec.json resolves with stdout parsed, or what pick makes of it', async () => {
    assert_eq(await exec.json(['echo', '{"items": [1, 2]}']), { items: [1, 2] });
    assert_eq(await exec.json(['echo', '{"items": [1, 2]}'], { pick: '.items[1]' }), 2);
    assert_eq((await exec_error(exec.json(['sh', '-c', 'exit 4']))).result.status, 4);
    assert_eq((await rejection(exec.json(['echo', 'nope']))).name, 'SyntaxError');
    assert_eq(
        // @ts-expect-error: check isn't an option of exec.json, on purpose
        thrown(() => exec.json(['true'], { check: false })).message.startsWith('bar.exec.json:'),
        true,
    );
});

test("exec's pick error points at the calling line", async () => {
    const call = exec(['echo', '[]'], { pick: '[.[] | ' });
    const line = frames(new Error().stack)[0].line - 1;
    const e = /** @type {Error & { fileName: string, lineNumber: number }} */ (
        await rejection(call)
    );
    assert_eq(e.name, 'PickError');
    assert_eq([e.fileName.endsWith('tests/js/core/commands.js'), e.lineNumber], [true, line]);
});

test('the named parsers', () => {
    assert_eq(parser('json')('{"a": 1}'), { a: 1 });
    assert_eq(parser('lines')('a\n\nb'), ['a', 'b']);
    assert_eq(parser('number')(' 42\n'), 42);
    assert_eq(parser(undefined)('x'), 'x');
    assert_eq(
        thrown(() => follow(['true'], /** @type {any} */ ({ parse: 'yaml' }))).message,
        `bar.follow: 'parse': expected 'json', 'lines', 'number', 'text' or a function, got the string "yaml"`,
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
