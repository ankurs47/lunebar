// The error helpers in report.js that the layer shares: what counts as an abort, and errors as text.
import { host_error } from 'lunebar:/lunebar/host.js';
import { error_text, is_abort, message_of, unless_aborted } from 'lunebar:/lunebar/report.js';
import { AbortError } from 'lunebar:/lunebar/task.js';
import { assert_eq, run, test } from './harness.js';

test('ours and the host’s AbortErrors are aborts; other values are not', () => {
    assert_eq(is_abort(new AbortError()), true);
    assert_eq(is_abort(host_error({ name: 'AbortError', message: 'cancelled' })), true);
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

await run();
