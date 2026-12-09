// The `status:` common prop (widgets.md): one of `.pending`, `.failed` and `.stale` at a time, a
// failure line in the tooltip, and on a dropdown's content a "Loading…" or "Update failed" line.
// Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/mount.js';
import { action, derive, dropdown, follow, on_cleanup, source, state, w } from 'lunebar';
import { assert_eq, live, needs_display, run, settle, test, thrown, wait } from './harness.js';

needs_display();

/** @typedef {import('lunebar:/lunebar/host_functions.js').Inspected} Tree */

const output = { connector: 'DP-1', make: '', model: '', description: '' };

/**
 * `child` built as on a bar under an owner of its own; `shown` puts it in a window, which a
 * dropdown's popover needs.
 *
 * @param {any} child
 * @param {{ shown?: boolean }} [opts]
 */
async function mount(child, { shown = false } = {}) {
    const owner = new Owner(current_owner());
    const widget = build(child, new Mount({ output, bar: 'main', position: 'top', owner }));
    if (shown) {
        const window = host.test_window(widget.id);
        on_cleanup(() => host.free(window));
        for (let i = 0; i < 100 && !widget.geometry(); i++) await wait(20);
    }
    return { widget, owner, tree: () => host.inspect(widget.id) };
}

/**
 * The status classes `t` has.
 *
 * @param {Tree} t
 */
const phases = (t) => t.classes.filter((c) => ['pending', 'failed', 'stale'].includes(c));

/**
 * An async derive whose result is what `mode` holds: `'fail'` throws an error with a `reason`.
 *
 * @param {import('lunebar:/lunebar/signal.js').State<string>} mode
 */
function feed(mode) {
    return derive(function* () {
        const m = mode.get();
        yield wait(1);
        if (m === 'fail') throw Object.assign(new Error('http get: 503'), { reason: '503 <down>' });
        return m;
    });
}

test('pending, then failed, then no class, then stale: one at a time', async () => {
    const mode = state();
    const d = feed(mode);
    const { tree } = await mount(w.label(d, { status: d }));
    await settle();
    assert_eq(phases(tree()), ['pending']);
    mode.set('fail');
    await wait(20);
    assert_eq(phases(tree()), ['failed']);
    mode.set('up');
    await wait(20);
    assert_eq(phases(tree()), []);
    mode.set('fail');
    await wait(20);
    assert_eq(phases(tree()), ['stale']);
});

test('the tooltip gets the failure line, after its own text', async () => {
    const mode = state('fail');
    const d = feed(mode);
    const { widget } = await mount(w.label('x', { status: d, tooltip: 'Weather' }));
    await wait(20);
    const tooltip = () => widget.get('tooltip_markup');
    assert_eq(tooltip(), 'Weather\nUpdate failed just now: 503 &#60;down&#62;');
    mode.set('up');
    await wait(20);
    assert_eq(tooltip(), 'Weather');
});

test("without a tooltip, the line is the tooltip; an error's message stands in for a reason", async () => {
    const d = derive(function* () {
        yield wait(1);
        throw new Error('no route');
    });
    const { widget } = await mount(w.label('x', { status: d }));
    await wait(20);
    assert_eq(widget.get('tooltip_markup'), 'Update failed just now: no route');
});

test('an action is pending while it runs, and failed after a failure', async () => {
    let fail = false;
    const join = action(function* () {
        yield wait(5);
        if (fail) throw new Error('wrong password');
    });
    const { tree, widget } = await mount(w.button('Join', { status: join, on_click: join }));
    join();
    await settle();
    assert_eq(phases(tree()), ['pending']);
    await wait(20);
    assert_eq(phases(tree()), []);
    fail = true;
    join();
    await wait(20);
    assert_eq(phases(tree()), ['failed']);
    assert_eq(widget.get('tooltip_markup'), 'Failed: wrong password');
});

test('a plain source and bar.follow are pending until their first value', async () => {
    const s = source(() => {});
    const f = follow(['sleep', '10']);
    const { tree } = await mount(w.row([w.label('a', { status: s }), w.label('b', { status: f })]));
    await settle();
    assert_eq(tree().children.map(phases), [['pending'], ['pending']]);
});

test("a dropdown's content gets a Loading… line, then the failure, then none", async () => {
    const mode = state();
    const d = feed(mode);
    const content = () => w.column(['rows'], { status: d });
    const { tree } = await mount(w.button('x', { name: 'weather', dropdown: content }), {
        shown: true,
    });
    dropdown.open('weather');
    await settle();
    const line = () => find(tree(), 'status_line');
    assert_eq(
        [line()?.text, line()?.visible, phases(/** @type {Tree} */ (line()))],
        ['Loading…', true, ['pending']],
    );
    mode.set('fail');
    await wait(20);
    assert_eq(
        [line()?.text, phases(/** @type {Tree} */ (line()))],
        ['Update failed: 503 <down>', ['failed']],
    );
    mode.set('up');
    await wait(20);
    assert_eq(line()?.visible, false);
    dropdown.close();
});

test('only a container gets the line; a label keeps the classes and tooltip only', async () => {
    const d = feed(state());
    const { tree } = await mount(
        w.button('x', { name: 'one', dropdown: () => w.label('rows', { status: d }) }),
        { shown: true },
    );
    dropdown.open('one');
    await settle();
    assert_eq(find(tree(), 'status_line'), undefined);
    dropdown.close();
});

test('anything else is an error at the call', () => {
    const message = thrown(() => w.label('x', { status: state(1) })).message;
    assert_eq(message.includes("'status'"), true, message);
    assert_eq(thrown(() => w.label('x', { status: () => 1 })).message.includes("'status'"), true);
});

test("unmounting frees the status's bindings and its minute timer", async () => {
    /** @type {WeakRef<object>[]} */
    const refs = [];
    const before = live('widgets');
    const { owner } = await (() => {
        const d = feed(state('fail'));
        refs.push(new WeakRef(d));
        return mount(w.label('x', { status: d, tooltip: 'Weather' }));
    })();
    await wait(20);
    owner.dispose();
    await settle();
    host.gc();
    assert_eq(live('widgets'), before);
    assert_eq(refs[0].deref(), undefined);
});

/**
 * The first node under `t` with class `c`.
 *
 * @param {Tree} t
 * @param {string} c
 * @returns {Tree | undefined}
 */
function find(t, c) {
    if (t.classes.includes(c)) return t;
    for (const child of t.children) {
        const found = find(child, c);
        if (found) return found;
    }
    return undefined;
}

await run();
