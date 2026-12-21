// Every widget in `w` has an example (tools/docs/shots/examples/<name>.js) shown in the docs'
// Widgets or Built-ins page, with its screenshots, unless it is listed here with the reason it
// has none: a new widget fails this test until it is documented or exempted. Needs no display.

import { host } from 'lunebar:/lunebar/core/host.js';
import { info } from 'lunebar:/lunebar/core/paths.js';
import { assert_eq, run, test } from '../harness.js';

const { w } = await import('lunebar');

/** Widgets with no example of their own, and why. */
const EXEMPT = {
    caption: 'a text role, shown by the w.text example',
    detail: 'a text role, shown by the w.text example',
    display: 'a text role, shown by the w.text example',
    note: 'a text role, shown by the w.text example',
    title: 'a text role, shown by the w.text example',
    define: 'not a widget: the tutorial defines one',
    dropdown: 'the content of another widget, shown by the examples that open one',
    image: 'needs a picture file to show',
    notifications: 'needs a notification source the screenshots can fake',
    stay_awake:
        'stays hidden in the screenshots (no inhibitor service to fake); no picture to show',
    urgent: 'stays hidden in the screenshots; no picture to show',
    weather: 'needs an HTTP fake for its forecast',
};

if (!info.test_file)
    throw new Error('docs_examples: info.test_file is unset, cannot find the repo');
const root = info.test_file.replace(/\/tests\/js\/.*$/, '');

/** Whether a page holds an example block for `name`, with or without alt text. */
const has_block = (/** @type {string} */ pages, /** @type {string} */ name) =>
    new RegExp(`<!-- example: ${name}( |-->)`).test(pages);
const page = (/** @type {string} */ name) => host.read_text(`${root}/docs/${name}.html`) ?? '';
const pages = page('widgets') + page('builtins');

test('every widget has an example, on a page, with its screenshots', () => {
    const lacking = Object.keys(w)
        .filter((name) => !(name in EXEMPT))
        .filter((name) => {
            const example = host.read_text(`${root}/tools/docs/shots/examples/${name}.js`);
            const shown = has_block(pages, name);
            const pictures = ['light', 'dark'].every((scheme) =>
                host.file_exists(`${root}/docs/shots/${name}-${scheme}.png`),
            );
            return example === null || !shown || !pictures;
        });
    assert_eq(
        lacking,
        [],
        'widgets with no example (add tools/docs/shots/examples/<name>.js, run shots.sh)',
    );
});

test('an exemption is dropped once the widget has an example, and names a widget', () => {
    const stale = Object.keys(EXEMPT).filter(
        (name) =>
            !(name in w) ||
            (host.read_text(`${root}/tools/docs/shots/examples/${name}.js`) !== null &&
                has_block(pages, name)),
    );
    assert_eq(stale, [], 'exemptions that no longer apply');
});

await run();
