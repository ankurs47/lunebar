// `env` (api.md, "Environment"): the bar's environment as a frozen plain object.

import { env } from 'lunebar';
import { assert_eq, run, test } from '../harness.js';

test('a known variable is its value', () => {
    assert_eq(typeof env.PATH, 'string');
});

test('a missing variable is undefined', () => {
    assert_eq(env.LUNEBAR_SURELY_NOT_SET, undefined);
});

test('the object is frozen', () => {
    assert_eq(Object.isFrozen(env), true);
});

test('GTK_THEME is as the bar was started with', () => {
    assert_eq(env.GTK_THEME, 'Adwaita:dark');
});

await run();
