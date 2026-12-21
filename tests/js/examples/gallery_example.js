// The gallery example (examples/gallery/): its config is valid, and its bar and every page's
// dropdown build without throwing or logging an error, so the gallery keeps up with API changes.
// Needs a display, so it skips (exit 77) without one; run it in headless Sway.

import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { bar_specs } from 'lunebar:/lunebar/runtime/bars.js';
import { validate } from 'lunebar:/lunebar/runtime/config.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { assert_eq, needs_display, run, settle, test, until, wait } from '../harness.js';

needs_display();

const { dropdown, on_cleanup, w } = await import('lunebar');
const { assert_frees, output, texts, with_class } = await import('../tree.js');
// Paths tsc doesn't follow: the example is checked as a config is (tools/types/jsconfig.json).
const example = '../../../examples/gallery/gallery.js';
const entry_point = '../../../examples/gallery/init.js';
/** @type {{ gallery: () => any[], page: (p: any) => any, config: any,
 *   PAGES: { name: string, title: string }[] }} */
const { gallery, page, config, PAGES } = await import(example);
/** @type {{ default: any }} */
const init = await import(entry_point);

/**
 * The errors logged while `fn` runs, as `file:line: message`; a reactive prop's bad value is
 * logged, not thrown.
 *
 * @param {() => Promise<unknown>} fn
 */
async function errors(fn) {
    /** @type {string[]} */
    const seen = [];
    const log = host.log;
    host.log = (level, source, target, file, line, message) => {
        if (level === 'error') seen.push(`${file}:${line}: ${message}`);
        log(level, source, target, file, line, message);
    };
    try {
        await fn();
    } finally {
        host.log = log;
    }
    return seen;
}

/**
 * The bar's entries in a window of their own, which their dropdowns' popovers need; on a bar of
 * their own, so the free check can build them again on `main` without clashing dropdown names.
 */
async function on_window() {
    const owner = new Owner(current_owner());
    const widget = build(w.row(gallery()), new Mount({ output, bar: 'gallery', owner }));
    const window = host.test_window(widget.id);
    on_cleanup(() => host.free(window));
    for (let i = 0; i < 100 && !widget.geometry(); i++) await wait(20);
    return () => host.inspect(widget.id);
}
/** @type {() => import('../tree.js').Tree} */
let tree = () => {
    throw new Error('not built');
};
const build_errors = await errors(async () => {
    tree = await on_window();
    await until(() => texts(tree()).length > 0);
});

test('init.js exports the config, which is valid', () => {
    assert_eq(init.default, config, 'the default export');
    assert_eq(validate(config), [], 'its structure');
    assert_eq(bar_specs(config.bars).length, 1, 'its bars');
});

test('the bar has an entry per page, built without errors', () => {
    assert_eq(build_errors, [], 'errors logged');
    assert_eq(
        texts(tree()),
        PAGES.map((p) => p.title),
    );
});

test('every page opens with its header and sections, without errors', async () => {
    const logged = await errors(async () => {
        for (const p of PAGES) {
            dropdown.open(p.name);
            await settle();
            const [content] = with_class(tree(), 'gallery');
            assert_eq(texts(content)[0], p.title, `${p.name}'s header`);
            assert_eq(with_class(content, 'section').length > 0, true, `${p.name}'s sections`);
            dropdown.close();
            await settle();
        }
    });
    assert_eq(logged, [], 'errors logged');
});

test('the bar and every page free', async () => {
    await assert_frees(() => w.row(gallery()));
    for (const p of PAGES) await assert_frees(() => page(p));
});

await run();
