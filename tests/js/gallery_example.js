// The gallery example (examples/gallery/): its bar and every page's dropdown build without errors,
// so the gallery keeps up with API changes. Needs a display, so it skips (exit 77) without one; run
// it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/mount.js';
import { assert_eq, needs_display, run, settle, test, until, wait } from './harness.js';

needs_display();

const { dropdown, on_cleanup, w } = await import('lunebar');
const { assert_frees, output, texts, with_class } = await import('./tree.js');
// A path tsc doesn't follow: the example is checked as a config is (tools/types/jsconfig.json).
const example = '../../examples/gallery/gallery.js';
/** @type {{ gallery: () => any[], page: (p: any) => any, config: any,
 *   PAGES: { name: string, title: string }[] }} */
const { gallery, page, config, PAGES } = await import(example);

/** The bar's entries in a window of their own, which their dropdowns' popovers need. */
async function on_window() {
    const owner = new Owner(current_owner());
    const widget = build(w.row(gallery()), new Mount({ output, bar: 'main', owner }));
    const window = host.test_window(widget.id);
    on_cleanup(() => host.free(window));
    for (let i = 0; i < 100 && !widget.geometry(); i++) await wait(20);
    return () => host.inspect(widget.id);
}
const tree = await on_window();
await until(() => texts(tree()).length > 0);

test('the bar has an entry per page', () => {
    assert_eq(
        texts(tree()),
        PAGES.map((p) => p.title),
    );
    assert_eq(config.bars.main.center.length, PAGES.length, 'the config’s entries');
});

test('every page opens with its header and sections', async () => {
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

test('every page frees', async () => {
    for (const p of PAGES) await assert_frees(() => page(p));
});

await run();
