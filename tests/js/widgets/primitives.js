// The second set of widget primitives (widgets.md, #36): containers, meters and inputs. Needs a
// display, so it skips (exit 77) without one; run it in headless Sway:
// `tools/bench/run.sh cargo test --test js`.
import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { cell_positions } from 'lunebar:/lunebar/widgets/primitives/grid.js';
import { offset_bands } from 'lunebar:/lunebar/widgets/primitives/progress.js';
import { on_release, settling, snapped } from 'lunebar:/lunebar/widgets/primitives/slider.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { source, state, w } from 'lunebar';
import { assert_eq, needs_display, run, settle, test, thrown, wait } from '../harness.js';

needs_display();

/**
 * @typedef {{ type: string, classes: string[], visible: boolean, text: string | null,
 *   cell: { column: number, row: number, width: number } | null, children: Tree[] }} Tree
 * @typedef {import('lunebar:/lunebar/widgets/runtime/widget.js').Widget} Widget
 */

/**
 * @param {any} child
 * @returns {Widget}
 */
function mount(child) {
    return build(child, new Mount({ owner: new Owner(current_owner()) }));
}

/**
 * @param {Widget} widget
 * @returns {Tree}
 */
function tree(widget) {
    return host.inspect(widget.id);
}

/**
 * Every node under `t`, depth first.
 *
 * @param {Tree} t
 * @returns {Tree[]}
 */
function nodes(t) {
    return [t, ...t.children.flatMap(nodes)];
}

test('cell positions: left to right, wrapping, spans', () => {
    assert_eq(cell_positions([1, 1, 1], 2), [
        [0, 0, 1],
        [1, 0, 1],
        [0, 1, 1],
    ]);
    assert_eq(cell_positions([1, 2, 3], 2), [
        [0, 0, 1],
        [0, 1, 2],
        [0, 2, 2],
    ]);
});

test('offset bands: each mark names the band above it', () => {
    assert_eq(offset_bands({ alarm: 90, warn: 70 }, 0, 100), [
        ['normal', 70],
        ['warn', 90],
        ['alarm', 100],
    ]);
    assert_eq(
        offset_bands({ warn: 70 }, 0, 50),
        [
            ['normal', 50],
            ['warn', 50],
        ],
        'clamped to the range',
    );
    assert_eq(offset_bands({}, 0, 100), []);
});

test('snapping to the step, within the range', () => {
    assert_eq(
        [snapped(3.4, 0, 10, 1), snapped(0.29, 0, 1, 0.1), snapped(12, 0, 10, 5)],
        [3, 0.3, 10],
    );
});

test('separator and spinner', () => {
    const line = mount(w.separator({ orientation: 'vertical' }));
    assert_eq([tree(line).type, line.get('orientation')], ['GtkSeparator', 'vertical']);
    const spinning = state(true);
    const spinner = mount(w.spinner(spinning));
    assert_eq(spinner.get('spinning'), true);
    assert_eq(mount(w.spinner()).get('spinning'), true, 'spinning by default');
});

test('progress: a horizontal bar is centered vertically unless given valign', () => {
    assert_eq(mount(w.progress(1)).get('valign'), 'center');
    assert_eq(mount(w.progress(1, { valign: 'end' })).get('valign'), 'end');
    const upright = mount(w.progress(1, { orientation: 'vertical' }));
    assert_eq(
        [upright.get('valign'), upright.get('inverted')],
        ['fill', true],
        'fills from the bottom',
    );
});

test('progress: a reactive orientation moves the centering with it', async () => {
    const o = state(/** @type {'horizontal' | 'vertical'} */ ('horizontal'));
    const bar = mount(w.progress(1, { orientation: o }));
    assert_eq(bar.get('valign'), 'center');
    o.set('vertical');
    await settle();
    assert_eq([bar.get('orientation'), bar.get('valign')], ['vertical', 'fill']);
});

test('progress: the value is shown again when the range grows', async () => {
    const max = state(50);
    const bar = mount(w.progress(80, { max }));
    assert_eq(bar.get('value'), 50);
    max.set(100);
    await settle();
    assert_eq(bar.get('value'), 80);
});

test("progress: marks become the filled block's class", async () => {
    const level = state(50);
    const bar = mount(w.progress(level, { marks: { warn: 70, alarm: 90 } }));
    const filled = () => nodes(tree(bar)).find((n) => n.classes.includes('filled'))?.classes ?? [];
    assert_eq(filled().includes('normal'), true);
    level.set(95);
    await settle();
    assert_eq([filled().includes('alarm'), filled().includes('normal')], [true, false]);
});

test('graph: values, kind and an unset scale', async () => {
    const values = state([1, 2, null, 3]);
    const graph = mount(w.graph(values, { kind: 'area', max: 10 }));
    assert_eq(
        [tree(graph).type, graph.get('values'), graph.get('kind')],
        ['LunebarGraph', [1, 2, 3], 'area'],
    );
    assert_eq([graph.get('max'), Number.isNaN(graph.get('min'))], [10, true]);
    values.set([4]);
    await settle();
    assert_eq(graph.get('values'), [4]);
});

test('graph: a scale or reference that is pending or null is unset', async () => {
    const reference = source(() => {});
    const max = state(/** @type {number | null} */ (5));
    const graph = mount(w.graph([1, 2], { reference, max }));
    assert_eq(Number.isFinite(graph.get('reference')), false, 'pending');
    max.set(null);
    await settle();
    assert_eq(Number.isFinite(graph.get('max')), false, 'null');
    const nan = thrown(() => graph.set('min', Number.NaN)).message;
    assert_eq(nan, 'set: LunebarGraph.min: out of range', 'an error, not a crash');
});

test('slider: shows its signal; user moves call on_change snapped and throttled', async () => {
    const volume = state(30);
    /** @type {number[]} */
    const changes = [];
    const slider = mount(
        w.slider(volume, {
            max: 50,
            step: 5,
            on_change: (/** @type {number} */ v) => changes.push(v),
        }),
    );
    assert_eq([slider.get('adjustment.value'), slider.get('adjustment.upper')], [30, 50]);
    slider.emit('change', 12);
    slider.emit('change', 41);
    assert_eq(changes, [10], 'the first at once');
    await wait(80);
    assert_eq(changes, [10, 40], 'the latest after the wait');
    volume.set(40);
    await settle();
    assert_eq(slider.get('adjustment.value'), 40);
});

test('slider: sets a writable value, snapped', async () => {
    const volume = state(30);
    const slider = mount(w.slider(volume, { step: 5 }));
    slider.emit('change', 47);
    await settle();
    assert_eq([volume.peek(), slider.get('adjustment.value')], [45, 45]);
});

// The pointer's hold can't be emitted, so the settling it starts is tested on its own.
test('slider: let go after a move, it waits for the signal, or puts it back', async () => {
    let shown = 0;
    const owner = new Owner(null);
    const s = owner.run(() => settling(() => shown++, 20));
    s.hold(true);
    s.hold(false);
    assert_eq(s.waiting(), false, 'a press with no move waits for nothing');
    s.hold(true);
    s.moved();
    s.hold(false);
    assert_eq(s.waiting(), true, 'the old value is not shown while a slow service writes');
    s.arrived();
    assert_eq(s.waiting(), false, 'the answer ends the wait');
    s.hold(true);
    s.moved();
    s.hold(false);
    await wait(40);
    assert_eq([s.waiting(), shown], [false, 1], 'no answer: the signal shows again');
    owner.dispose();
});

test('slider: live: false sets once on release; a move with nothing held at once', () => {
    /** @type {number[]} */
    const changes = [];
    const changed = on_release((v) => changes.push(v));
    changed.hold(true);
    changed.move(10, true);
    changed.move(20, true);
    assert_eq(changes, [], 'nothing while dragged');
    changed.hold(false);
    assert_eq(changes, [20], 'the last move on release');
    changed.move(30, false);
    changed.hold(false);
    assert_eq(changes, [20, 30], 'a scroll at once, and nothing left to set on release');
});

test('slider: a null value shows the lower end', async () => {
    const slider = mount(w.slider(state(null), { min: 10 }));
    assert_eq(slider.get('adjustment.value'), 10);
});

test('inputs: with nothing to set, the call throws', () => {
    assert_eq(
        thrown(() => w.slider(() => 5)).message,
        'w.slider: give on_change, or a writable signal to set',
    );
    assert_eq(
        thrown(() => w.switch(true)).message,
        'w.switch: give on_toggle, or a writable signal to set',
    );
});

test('switch: sets a writable value', async () => {
    const on = state(false);
    const sw = mount(w.switch(on));
    sw.emit('toggle', true);
    await settle();
    assert_eq([on.peek(), sw.get('state')], [true, true]);
});

test('switch: a flip asks on_toggle and leaves the state to the signal', async () => {
    const on = state(false);
    /** @type {boolean[]} */
    const asked = [];
    const sw = mount(w.switch(on, { on_toggle: (/** @type {boolean} */ v) => asked.push(v) }));
    sw.emit('toggle');
    assert_eq([asked, sw.get('state')], [[true], false]);
    on.set(true);
    await settle();
    assert_eq([sw.get('state'), sw.get('active'), asked], [true, true, [true]]);
});

test('switch: a signal set inside on_toggle shows, checked both ways', async () => {
    const on = state(false);
    const sw = mount(w.switch(on, { on_toggle: (/** @type {boolean} */ v) => on.set(v) }));
    const checked = () => /** @type {{ checked: boolean }} */ (host.inspect(sw.id)).checked;
    sw.emit('toggle');
    await settle();
    assert_eq([sw.get('state'), sw.get('active'), checked()], [true, true, true]);
    sw.emit('toggle');
    await settle();
    assert_eq([sw.get('state'), sw.get('active'), checked()], [false, false, false]);
});

test('switch: an on_toggle Promise that fails puts the switch back', async () => {
    const on = state(false);
    const sw = mount(
        w.switch(on, { on_toggle: () => Promise.reject(new Error('no')).catch(() => {}) }),
    );
    sw.emit('toggle');
    assert_eq(sw.get('active'), true, 'pending while it runs');
    await settle();
    assert_eq([sw.get('state'), sw.get('active')], [false, false], 'back to the signal');
});

test('switch: a generator on_toggle keeps its owner across waits', async () => {
    const on = state(false);
    /** @type {unknown[]} */
    const owners = [];
    const sw = mount(
        w.switch(on, {
            on_toggle: function* (/** @type {boolean} */ v) {
                owners.push(current_owner());
                yield Promise.resolve();
                owners.push(current_owner());
                yield Promise.resolve();
                on.set(v);
            },
        }),
    );
    sw.emit('toggle');
    await settle();
    await settle();
    assert_eq([owners.length, owners[0] !== null, owners[0] === owners[1]], [2, true, true]);
    assert_eq([sw.get('state'), sw.get('active')], [true, true]);
});

test('switch: closed mid-toggle, it leaves its freed widget alone', async () => {
    const on = state(false);
    /** @type {(v?: unknown) => void} */
    let finish = () => {};
    const owner = new Owner(current_owner());
    const sw = build(
        w.switch(on, { on_toggle: () => new Promise((resolve) => (finish = resolve)) }),
        new Mount({ owner }),
    );
    sw.emit('toggle');
    owner.dispose();
    finish();
    await settle();
    assert_eq(true, true, 'no error on the freed switch');
});

test('each: a plain item keeps its methods callable', async () => {
    /** @type {string[]} */
    const called = [];
    const items = state([{ id: 'a', name: 'A', run: () => called.push('a') }]);
    /** @type {any} */
    let first = null;
    mount(
        w.column([
            w.each(items, (/** @type {any} */ item) => {
                first = item;
                return w.label(item.name);
            }),
        ]),
    );
    first.run();
    items.set([{ id: 'a', name: 'A', run: () => called.push('a2') }]);
    await settle();
    first.run();
    assert_eq([first.name.get(), called], ['A', ['a', 'a2']], "the current item's method");
});

test('each: numbers and plain objects without an id are kept by index', async () => {
    const loads = state([12, 40, 12]);
    let built = 0;
    const counted = (/** @type {any} */ row) => {
        built++;
        return row;
    };
    const col = mount(w.column([w.each(loads, (/** @type {any} */ load) => counted(load))]));
    const texts = () => host.inspect(col.id).children.map((c) => c.text);
    assert_eq([texts(), built], [['12', '40', '12'], 3], 'equal readings are no clash');
    loads.set([5, 6, 7, 8]);
    await settle();
    assert_eq([texts(), built], [['5', '6', '7', '8'], 4], 'rows reused in place');
    const days = state([{ day: 'Mon' }, { day: 'Tue' }]);
    built = 0;
    const list = mount(w.column([w.each(days, (/** @type {any} */ d) => counted(d.day))]));
    days.set([{ day: 'Wed' }, { day: 'Thu' }]);
    await settle();
    assert_eq([host.inspect(list.id).children.map((c) => c.text), built], [['Wed', 'Thu'], 2]);
});

test('each: a key function gets the item and its index', async () => {
    /** @type {unknown[][]} */
    const seen = [];
    const key = (/** @type {string} */ item, /** @type {number} */ i) => {
        seen.push([item, i]);
        return i;
    };
    mount(w.column([w.each(['a', 'b'], (/** @type {string} */ s) => s, { key })]));
    assert_eq(seen, [
        ['a', 0],
        ['b', 1],
    ]);
});

test('scroll: a limit and the axis', () => {
    const scroll = mount(w.scroll(w.label('x'), { max_height: 200 }));
    assert_eq(
        ['max_content_height', 'vscrollbar_policy', 'hscrollbar_policy'].map((p) => scroll.get(p)),
        [200, 'automatic', 'never'],
    );
    const sideways = mount(w.scroll(['a', 'b'], { horizontal: true }));
    assert_eq(
        [sideways.get('hscrollbar_policy'), sideways.get('vscrollbar_policy')],
        ['automatic', 'never'],
    );
});

test('overlay: the first child is the base, the rest on top', () => {
    const overlay = mount(
        w.overlay([w.icon('mail-unread-symbolic'), w.label('3', { halign: 'end' })]),
    );
    const types = tree(overlay).children.map((c) => c.type);
    assert_eq(types.sort(), ['GtkImage', 'GtkLabel']);
});

test('stack: every page built, the shown one follows its signal', async () => {
    const page = state('main');
    const stack = mount(
        w.stack(page, { main: 'Main', wifi: w.label('Wi-Fi') }, { transition: 'slide_left_right' }),
    );
    assert_eq(
        [stack.get('visible_child_name'), stack.get('transition_type')],
        ['main', 'slide_left_right'],
    );
    assert_eq(tree(stack).children.length, 2);
    page.set('wifi');
    await settle();
    assert_eq(stack.get('visible_child_name'), 'wifi');
    page.set('nope');
    await settle();
    assert_eq(stack.get('visible_child_name'), 'wifi', 'an unknown page is not applied');
});

test('revealer: reveal follows its signal; duration in seconds', async () => {
    const open = state(false);
    const revealer = mount(
        w.revealer(open, w.label('details'), { duration: '100ms', transition: 'crossfade' }),
    );
    assert_eq([revealer.get('reveal_child'), revealer.get('transition_duration')], [false, 100]);
    open.set(true);
    await settle();
    assert_eq(revealer.get('reveal_child'), true);
});

test('grid: cells left to right, spans, and children inserted by w.each', async () => {
    const items = state(['b', 'c']);
    const wide = state(1);
    const grid = mount(
        w.grid(
            [w.label('a', { span: wide }), w.each(items, (/** @type {string} */ s) => w.label(s))],
            {
                columns: 2,
            },
        ),
    );
    // By text: GTK's child order isn't the cells' order.
    const cells = () =>
        Object.fromEntries(
            tree(grid)
                .children.map((c) => /** @type {const} */ ([c.text ?? '', c.cell]))
                .sort(([a], [b]) => a.localeCompare(b)),
        );
    assert_eq(cells(), {
        a: { column: 0, row: 0, width: 1 },
        b: { column: 1, row: 0, width: 1 },
        c: { column: 0, row: 1, width: 1 },
    });
    wide.set(2);
    items.set(['c', 'b', 'd']);
    await settle();
    assert_eq(cells(), {
        a: { column: 0, row: 0, width: 2 },
        b: { column: 1, row: 1, width: 1 },
        c: { column: 0, row: 1, width: 1 },
        d: { column: 0, row: 2, width: 1 },
    });
});

test('grid: a batch of changes attaches only the cells that moved, once', async () => {
    const items = state(['a', 'b', 'c', 'd']);
    mount(
        w.grid(
            w.each(items, (/** @type {string} */ s) => w.label(s)),
            { columns: 2 },
        ),
    );
    const real = host.invoke;
    let attaches = 0;
    host.invoke = (
        /** @type {number} */ id,
        /** @type {string} */ method,
        /** @type {any[]} */ ...rest
    ) => {
        if (method === 'attach') attaches++;
        return real(id, method, ...rest);
    };
    try {
        items.set(['a', 'b', 'c', 'd', 'e']);
        await settle();
        assert_eq(attaches, 1, 'only the new child is attached');
        attaches = 0;
        items.set(['b', 'a', 'c', 'd', 'e']);
        await settle();
        assert_eq(attaches, 2, 'the swapped pair, not the whole grid');
    } finally {
        host.invoke = real;
    }
});

test('grid: a layout pending when its owner is disposed attaches nothing', async () => {
    const items = state(['a']);
    const owner = new Owner(current_owner());
    build(w.grid(w.each(items, (/** @type {string} */ s) => w.label(s))), new Mount({ owner }));
    const real = host.invoke;
    let attaches = 0;
    host.invoke = (
        /** @type {number} */ id,
        /** @type {string} */ method,
        /** @type {any[]} */ ...rest
    ) => {
        if (method === 'attach') attaches++;
        return real(id, method, ...rest);
    };
    try {
        items.set(['a', 'b']);
        await settle();
        const settled = attaches;
        items.set(['a', 'b', 'c']);
        owner.dispose();
        await settle();
        assert_eq(attaches, settled, 'no attach after the owner is disposed');
    } finally {
        host.invoke = real;
    }
});

test('widget: add_class and remove_class with no names make no host call', () => {
    const real = host.classes;
    let calls = 0;
    host.classes = (
        /** @type {number} */ id,
        /** @type {string[]} */ add,
        /** @type {string[]} */ del,
    ) => {
        calls++;
        return real(id, add, del);
    };
    try {
        const label = mount(w.label('x'));
        label.add_class();
        label.remove_class();
        assert_eq(calls, 0, 'no class prop, no names: no host call at all');
    } finally {
        host.classes = real;
    }
});

test('grid: homogeneous gives equal columns', async () => {
    const even = state(true);
    const grid = mount(w.grid([w.label('a'), w.label('b')], { homogeneous: even }));
    assert_eq(grid.get('column_homogeneous'), true);
    even.set(false);
    await settle();
    assert_eq(grid.get('column_homogeneous'), false);
});

test('flow: children in order through w.each, with spacing', async () => {
    const items = state(['a', 'b', 'c']);
    const flow = mount(
        w.flow([w.each(items, (/** @type {string} */ s) => w.label(s))], {
            spacing: 4,
            max_per_line: 2,
        }),
    );
    const texts = () => tree(flow).children.map((c) => c.children[0].text);
    assert_eq(texts(), ['a', 'b', 'c']);
    assert_eq(
        [flow.get('row_spacing'), flow.get('max_children_per_line'), flow.get('selection_mode')],
        [4, 2, 'none'],
    );
    items.set(['c', 'a']);
    await settle();
    assert_eq(texts(), ['c', 'a']);
});

test('flow: a hidden child leaves no gap; its slot hides with it', async () => {
    const shown = state(false);
    const flow = mount(w.flow([w.label('a'), w.label('b', { visible: shown }), w.label('c')]));
    const slots = () => tree(flow).children.map((c) => c.visible);
    assert_eq(slots(), [true, false, true]);
    shown.set(true);
    await settle();
    assert_eq(slots(), [true, true, true]);
});

test('options are checked when the blueprint is made', () => {
    const message = (/** @type {() => unknown} */ fn) => thrown(fn).message;
    assert_eq(message(() => w.progress(1, { marks: { warn: '70' } })).includes("'marks'"), true);
    assert_eq(
        message(() => w.revealer(true, 'x', { duration: 'soon' })).includes("'duration'"),
        true,
    );
    assert_eq(message(() => w.stack('a', {})).includes("'pages'"), true);
    assert_eq(message(() => w.stack('a')).includes("'pages' is missing"), true);
});

test("a range above the default one: min isn't clamped to the old max", async () => {
    const bar = mount(w.progress(150, { min: 120, max: 200 }));
    assert_eq(
        ['min_value', 'max_value', 'value'].map((p) => bar.get(p)),
        [120, 200, 150],
    );
    const low = state(120);
    const slider = mount(w.slider(150, { min: low, max: 200, on_change: () => {} }));
    assert_eq(
        ['lower', 'upper', 'value'].map((p) => slider.get(`adjustment.${p}`)),
        [120, 200, 150],
    );
    low.set(-50);
    await settle();
    assert_eq(slider.get('adjustment.lower'), -50);
});

await run();
