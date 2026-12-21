// The `status:` common prop (widgets.md): one of `.pending`, `.failed` and `.stale` at a time, a
// failure line in the tooltip, and on a dropdown's content a "Loading…" or "Update failed" line.
// Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { action, derive, dropdown, follow, source, state, w } from 'lunebar';
import {
    assert_eq,
    live,
    needs_display,
    run,
    settle,
    test,
    test_owner,
    thrown,
    until,
    wait,
} from '../harness.js';

needs_display();

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */

const output = { connector: 'DP-1', make: '', model: '', description: '' };

/**
 * `child` built as on a bar under an owner of its own; `shown` puts it in a window, which a
 * dropdown's popover needs.
 *
 * @param {any} child
 * @param {{ shown?: boolean }} [opts]
 */
async function mount(child, { shown = false } = {}) {
    const owner = new Owner(test_owner());
    const widget = build(child, new Mount({ output, bar: 'main', position: 'top', owner }));
    if (shown) {
        const window = host.test_window(widget.id);
        test_owner().on_cleanup(() => host.free(window));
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
 * @param {import('lunebar:/lunebar/reactive/signal.js').State<string>} mode
 */
function feed(mode) {
    return derive(function* () {
        const m = mode.get();
        yield wait(1);
        if (m === 'fail') throw Object.assign(new Error('http get: 503'), { reason: '503 <down>' });
        return m;
    });
}

/**
 * Resolves once `done()` holds and the widgets have caught up: no fixed waits, which a slow CI
 * runner outlasts.
 *
 * @param {() => boolean} done
 */
async function settled(done) {
    await until(done);
    await settle();
}

/** @typedef {{ error: import('lunebar:/lunebar/reactive/signal.js').State<unknown>, peek: () => unknown }} Feed */

/** @param {Feed} d */
const failed = (d) => settled(() => d.error.peek() !== null);

/**
 * @param {Feed} d
 * @param {unknown} value
 */
const succeeded = (d, value) => settled(() => d.error.peek() === null && d.peek() === value);

test('pending, then failed, then no class, then stale: one at a time', async () => {
    const mode = state();
    const d = feed(mode);
    const { tree } = await mount(w.label(d, { status: d }));
    await settle();
    assert_eq(phases(tree()), ['pending']);
    mode.set('fail');
    await failed(d);
    assert_eq(phases(tree()), ['failed']);
    mode.set('up');
    await succeeded(d, 'up');
    assert_eq(phases(tree()), []);
    mode.set('fail');
    await failed(d);
    assert_eq(phases(tree()), ['stale']);
});

test('the tooltip gets the failure line, after its own text', async () => {
    const mode = state('fail');
    const d = feed(mode);
    const { widget } = await mount(w.label('x', { status: d, tooltip: 'Weather' }));
    await failed(d);
    const tooltip = () => widget.get('tooltip_text');
    assert_eq(tooltip(), 'Weather\nUpdate failed just now: 503 <down>');
    mode.set('up');
    await succeeded(d, 'up');
    assert_eq(tooltip(), 'Weather');
});

test('after a tooltip_markup, the failure line is escaped', async () => {
    const d = feed(state('fail'));
    const { widget } = await mount(w.label('x', { status: d, tooltip_markup: '<b>Weather</b>' }));
    await failed(d);
    assert_eq(
        widget.get('tooltip_markup'),
        '<b>Weather</b>\nUpdate failed just now: 503 &#60;down&#62;',
    );
});

test("without a tooltip, the line is the tooltip; an error's message stands in for a reason", async () => {
    // Typed: a derive that only throws would be an `AsyncDerive<never>`, which no status takes.
    const d = derive(
        /** @returns {Generator<unknown, string>} */ function* () {
            yield wait(1);
            throw new Error('no route');
        },
    );
    const { widget } = await mount(w.label('x', { status: d }));
    await failed(d);
    assert_eq(widget.get('tooltip_text'), 'Update failed just now: no route');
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
    await settled(() => !join.running.peek());
    assert_eq(phases(tree()), []);
    fail = true;
    join();
    await settled(() => join.error.peek() !== null);
    assert_eq(phases(tree()), ['failed']);
    assert_eq(widget.get('tooltip_text'), 'Failed: wrong password');
});

test('a plain source and bar.follow are pending until their first value', async () => {
    const s = source(() => {});
    const f = follow(['sleep', '10']);
    const { tree } = await mount(w.row([w.label('a', { status: s }), w.label('b', { status: f })]));
    await settle();
    assert_eq(tree().children.map(phases), [['pending'], ['pending']]);
});

test("w.panel's status: a Loading… line, then the failure, then none; never a class", async () => {
    const mode = state();
    const d = feed(mode);
    const content = () => w.panel({ title: 'Weather', status: d, body: 'rows' });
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
    await failed(d);
    assert_eq(
        [line()?.text, phases(/** @type {Tree} */ (line()))],
        ['Update failed: 503 <down>', ['failed']],
    );
    const panel = /** @type {Tree} */ (find(tree(), 'panel'));
    assert_eq(phases(panel), [], 'the panel, its header and actions, are never dimmed');
    mode.set('up');
    await succeeded(d, 'up');
    assert_eq(line()?.visible, false);
    dropdown.close();
});

test("only w.panel gets the line; a dropdown's column keeps the classes and tooltip", async () => {
    const d = feed(state());
    const { tree } = await mount(
        w.button('x', { name: 'one', dropdown: () => w.column(['rows'], { status: d }) }),
        { shown: true },
    );
    dropdown.open('one');
    await settle();
    assert_eq(find(tree(), 'status_line'), undefined);
    dropdown.close();
});

test('anything else is an error at the call', () => {
    // @ts-expect-error: not a status, on purpose
    const message = thrown(() => w.label('x', { status: state(1) })).message;
    assert_eq(message.includes("'status'"), true, message);
    // @ts-expect-error: not a status, on purpose
    assert_eq(thrown(() => w.label('x', { status: () => 1 })).message.includes("'status'"), true);
});

test("unmounting frees the status's bindings and its minute timer", async () => {
    /** @type {WeakRef<import('lunebar:/lunebar/reactive/async_derive.js').AsyncDerive>[]} */
    const refs = [];
    const before = live('widgets');
    const { owner } = await (() => {
        const d = feed(state('fail'));
        refs.push(new WeakRef(d));
        return mount(w.label('x', { status: d, tooltip: 'Weather' }));
    })();
    await settled(() => (refs[0].deref()?.error.peek() ?? null) !== null);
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
