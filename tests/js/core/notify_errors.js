// `notify_errors` (diagnostics.md, "Failed-edit notification"): on unless set to false, and checked.
import { ConfigError, notify_errors } from 'lunebar:/lunebar/runtime/config.js';
import { assert_eq, run, test, thrown } from '../harness.js';
import 'lunebar';

test('on by default, off with false', () => {
    assert_eq(notify_errors({}), true);
    assert_eq(notify_errors({ notify_errors: false }), false);
});

test('anything but a boolean is a ConfigError naming it', () => {
    // @ts-expect-error: the wrong type is the point
    const e = thrown(() => notify_errors({ notify_errors: 'no' }));
    assert_eq(e instanceof ConfigError, true);
    assert_eq(e.message.startsWith('notify_errors'), true, e.message);
});

await run();
