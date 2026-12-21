// The screenshot example (examples/screenshot/), clicked through its dropdown over the fakes in
// fixtures/screenshot/, which tests/js.rs puts first on the path; they note what they were given in
// $LUNEBAR_FAKES. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { assert_eq, needs_display, run, settle, test, wait } from '../harness.js';

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */

needs_display();

const { dropdown, exec, on_cleanup, read } = await import('lunebar');
const { assert_frees, has, with_class } = await import('../tree.js');
// A path tsc doesn't follow: the example is checked as a config is (tools/types/jsconfig.json),
// not strictly as the tests are.
const example = '../../../examples/screenshot/screenshot.js';
/** @type {{ screenshot: (options?: object) => any }} */
const { screenshot } = await import(example);

const notes = (await exec(['sh', '-c', 'printf %s "$LUNEBAR_FAKES"'])).stdout;
const folder = `${notes}/shots`;

/** The button in a window of its own, which its dropdown's popover needs. */
async function button() {
    const owner = new Owner(current_owner());
    const output = { connector: 'DP-1', make: '', model: '', description: '' };
    const widget = build(screenshot({ folder }), new Mount({ output, bar: 'main', owner }));
    const window = host.test_window(widget.id);
    on_cleanup(() => host.free(window));
    for (let i = 0; i < 100 && !widget.geometry(); i++) await wait(20);
    return () => host.inspect(widget.id);
}
const tree = await button();

/** @param {Tree | undefined} t */
const click = (t) => host.emit(Number(t?.id), 'clicked', null);

/** The open dropdown's tiles, opening it first. */
async function tiles() {
    dropdown.open('screenshot');
    await settle();
    return with_class(tree(), 'tile');
}

/** @param {string} delay the choice to click: '0', '3', ... */
async function choose(delay) {
    await tiles();
    click(with_class(tree(), 'choice').find((c) => has(c, delay)));
    await settle();
}

/**
 * Clicks `mode`'s tile, then waits for the shot to be copied: what grim was given, by line, or
 * `null` if it never ran.
 *
 * @param {string} mode
 */
async function shoot(mode) {
    await exec(['sh', '-c', 'rm -rf "$0"/grim "$0"/wl-copy "$0"/shots', notes]);
    click((await tiles()).find((t) => has(t, mode)));
    for (let i = 0; i < 50; i++) {
        const copied = await read(`${notes}/wl-copy`);
        if (copied) return /** @type {string} */ (await read(`${notes}/grim`)).trim().split('\n');
        await wait(20);
    }
    return null;
}

test("a tile per mode; a delay greys out the ones that don't wait", async () => {
    const sensitive = async () => (await tiles()).map((t) => t.sensitive);
    assert_eq(await sensitive(), [true, true, true, true]);
    await choose('3');
    assert_eq(await sensitive(), [false, true, true, false], 'area, screen, window, annotate');
    await choose('0');
    dropdown.close();
});

test('an area is picked with slurp, saved in the folder and copied', async () => {
    const [g, area, file] = (await shoot('area')) ?? [];
    assert_eq([g, area], ['-g', '10,20 30x40']);
    assert_eq(file.startsWith(`${folder}/Screenshot from `), true, file);
    assert_eq(await read(`${notes}/wl-copy`), 'png');
});

test('picking no area takes nothing', async () => {
    await exec(['touch', `${notes}/cancel`]);
    assert_eq(await shoot('area'), null);
    await exec(['rm', `${notes}/cancel`]);
});

test('a shot shows busy on the bar, and a tile cancels it', async () => {
    await exec(['touch', `${notes}/hang`]);
    assert_eq(await shoot('area'), null, 'slurp waits');
    const busy = () => with_class(tree(), 'busy').length > 0;
    assert_eq(busy(), true);
    const [tile] = await tiles();
    assert_eq(tile.sensitive, true);
    click(tile);
    await settle();
    assert_eq(busy(), false, 'cancelled');
    const slurps = await exec(['pgrep', '-f', 'sleep 60'], { check: false });
    assert_eq(slurps.stdout, '', 'slurp was killed');
    await exec(['rm', `${notes}/hang`]);
    dropdown.close();
});

test("a window is the focused one in Sway's tree", async () => {
    assert_eq((await shoot('window'))?.slice(0, 2), ['-g', '960,30 960x1050']);
});

test('a screen is the focused output', async () => {
    assert_eq((await shoot('screen'))?.[0], '-o');
});

test('the button frees', async () => {
    await assert_frees(() => screenshot({ name: 'another' }));
});

await run();
