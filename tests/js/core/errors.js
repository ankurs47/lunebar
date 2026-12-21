// The error helpers in report.js that the layer shares: what counts as an abort, and errors as text.
import { AbortError, host, host_error, PickError } from 'lunebar:/lunebar/core/host.js';
import {
    error_text,
    is_abort,
    message_of,
    unless_aborted,
    user_frame,
} from 'lunebar:/lunebar/core/report.js';
import { call_site, error_at } from 'lunebar:/lunebar/core/site.js';
import { assert_eq, run, test, thrown } from '../harness.js';

test('host errors arrive as the class their name says', () => {
    const as = (/** @type {string} */ name) => host_error({ name, message: 'm', reason: 'R' });
    assert_eq(as('AbortError') instanceof AbortError, true);
    assert_eq(as('PickError') instanceof PickError, true);
    assert_eq(as('TypeError') instanceof TypeError, true);
    assert_eq([as('Error').constructor, as('Error').message], [Error, 'm']);
    assert_eq(as('toString').constructor, Error, 'only names of ours');
});

test('host errors carry the host’s reason; ours have their own', () => {
    assert_eq(host_error({ name: 'Error', message: 'net: join: x', reason: 'X' }).reason, 'X');
    assert_eq(new AbortError().reason, 'Cancelled');
    assert_eq(new PickError('jq: bad').reason, 'Unexpected data');
});

test('a wrong argument throws a TypeError naming the host function', () => {
    // @ts-expect-error: the wrong argument under test
    const e = thrown(() => host.format_time(1, 0, null));
    assert_eq(e instanceof TypeError, true);
    assert_eq(e.message, 'format_time: argument 1: expected a string, got a number');
});

test('ours and the host’s AbortErrors are aborts; other values are not', () => {
    assert_eq(is_abort(new AbortError()), true);
    const cancelled = { name: 'AbortError', message: 'cancelled', reason: 'Cancelled' };
    assert_eq(is_abort(host_error(cancelled)), true);
    assert_eq(is_abort(new Error('AbortError')), false);
    assert_eq(is_abort({ name: 'AbortError' }), false);
});

test('unless_aborted passes on everything but an abort', () => {
    /** @type {unknown[]} */
    const seen = [];
    const handle = unless_aborted((e) => seen.push(message_of(e)));
    handle(new AbortError());
    handle(new Error('down'));
    handle('text');
    assert_eq(seen, ['down', 'text']);
});

test('error_text gives name and message, and the stack unless asked not to', () => {
    const e = new TypeError('bad');
    assert_eq(error_text(e, { stack: false }), 'TypeError: bad');
    assert_eq(error_text(e).startsWith('TypeError: bad\n'), true, 'stack follows');
    assert_eq(error_text(42), '42');
});

test('user_frame skips Lunebar’s own frames and parses only the first other one', () => {
    const stack = [
        '    at call_site (lunebar:/lunebar/core/site.js:14:12)',
        '    at lunebar:/lunebar/index.js:145:9',
        '    at make (/home/me/init.js:7:5)',
        '    at /home/me/init.js:20:1',
    ].join('\n');
    assert_eq(user_frame(stack), { file: '/home/me/init.js', line: 7, column: 5 });
    assert_eq(user_frame('    at f (lunebar:/lunebar/a.js:1:1)'), null, 'Lunebar called itself');
    assert_eq(user_frame(undefined), null);
});

test('call_site is the line that called, read after the call returned', () => {
    const [site, here] = [call_site(), user_frame(new Error().stack)];
    assert_eq(site?.file.endsWith('errors.js'), true, 'the test file, not the layer');
    assert_eq(site?.line, here?.line, 'the same line');
    const at = error_at(site, 'm');
    assert_eq(at.message, 'm');
    assert_eq(/** @type {{ lineNumber?: number }} */ (at).lineNumber, site?.line);
});

test('error_at without a site is a plain error', () => {
    const at = error_at(null, 'm');
    assert_eq([at.message, 'fileName' in at], ['m', false]);
});

await run();
