// bar.caps (capabilities.md): frozen booleans, unknown names throw with a suggestion.

import { guard } from 'lunebar:/lunebar/caps.js';
import { caps } from 'lunebar';
import { assert_eq, run, test } from './harness.js';

const NAMES = [
    'workspaces',
    'windows',
    'move_windows',
    'urgent',
    'fullscreen',
    'columns',
    'keyboard_layout',
    'modes',
    'overview',
    'power_off_monitors',
    'quit',
    'blur',
    'popup_keys',
    'window_capture',
];

/**
 * The message `fn` throws.
 *
 * @param {() => unknown} fn
 */
function thrown(fn) {
    try {
        fn();
    } catch (e) {
        return e instanceof Error ? e.message : String(e);
    }
    throw new Error('it did not throw');
}

test('every capability, each a boolean; none hold under --test', () => {
    assert_eq(Object.keys(caps), NAMES);
    assert_eq(
        NAMES.filter((n) => /** @type {Record<string, unknown>} */ (caps)[n] !== false),
        [],
    );
});

test('frozen', () => {
    assert_eq(Object.isFrozen(caps), true);
    assert_eq(
        thrown(() => {
            /** @type {Record<string, boolean>} */ (caps).windows = true;
        }).length > 0,
        true,
    );
});

test('an unknown name throws, suggesting the near one', () => {
    const misspelt = /** @type {Record<string, boolean>} */ (caps);
    assert_eq(
        thrown(() => misspelt.window),
        "bar.caps.window: unknown capability (did you mean 'windows'?)",
    );
    assert_eq(
        thrown(() => misspelt.zzz),
        'bar.caps.zzz: unknown capability',
    );
});

test('passing it along still works: await, JSON, the console', async () => {
    const shown = guard({ blur: true });
    assert_eq(await Promise.resolve(shown), shown);
    assert_eq(JSON.stringify(shown), '{"blur":true}');
    assert_eq(String(shown), '[object Object]');
});

await run();
