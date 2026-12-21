// load_styles (bridge/testing.rs), what the docs' screenshots put the bar's CSS on the display
// with: it returns the parse errors, and a second call replaces the first's sheets. Needs a
// display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { w } from 'lunebar';
import { assert_eq, needs_display, run, test } from '../harness.js';

needs_display();
const { opened } = await import('../tree.js');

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

test('a second call takes the first call’s rules off the display', () => {
    const width = (/** @type {ReturnType<typeof opened>} */ o) =>
        host.minimum_width(/** @type {number} */ (o.tree().id));
    // Each widget is built after the load it is measured against, and measured at once: GTK
    // restyles one that exists already when it likes, which a test doesn't wait for.
    host.load_styles(folder_with('.probe { min-width: 123px; }'));
    const before = opened(() => w.label('x', { class: 'probe' }));
    const applied = width(before) >= 123;
    host.load_styles(folder_with('.other { min-width: 5px; }'));
    const after = opened(() => w.label('x', { class: 'probe' }));
    const gone = width(after) < 123;
    before.dispose();
    after.dispose();
    assert_eq([applied, gone], [true, true], 'rule applied, then gone');
});

await run();
