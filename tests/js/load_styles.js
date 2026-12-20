// load_styles (bridge/testing.rs), what the docs' screenshots put the bar's CSS on the display
// with: it returns the parse errors, and a second call replaces the first's sheets. Needs a
// display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, test } from './harness.js';

needs_display();

/** @param {string} css */
function folder_with(css) {
    const dir = host.temp_dir();
    host.write_file(`${dir}/style.css`, css);
    return dir;
}

test('a folder without errors loads clean', () => {
    assert_eq(host.load_styles(folder_with('.probe { color: red; }')), [], 'errors');
});

test('a broken style.css reports its file and line', () => {
    const errors = host.load_styles(folder_with('.probe {\n  color: ;\n}'));
    assert_eq(errors.length, 1, 'one error');
    assert_eq(/style\.css:\d+/.test(errors[0] ?? ''), true, errors[0]);
});

test('a second call replaces the first, so the old errors are gone', () => {
    host.load_styles(folder_with('.probe {\n  color: ;\n}'));
    assert_eq(host.load_styles(folder_with('.probe { color: blue; }')), [], 'errors');
});

await run();
