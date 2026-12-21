// A bar's content built per output (#122): sections in a centre box, `.module` on their children,
// components given the mount's context, and everything owned until the content goes. Needs a
// display, so it skips (exit 77) without one; run it in headless Sway.

import { host } from 'lunebar:/lunebar/core/host.js';
import { bar_specs, build_content } from 'lunebar:/lunebar/runtime/bars.js';
import { on_cleanup, state, w } from 'lunebar';
import { assert_eq, needs_display, run, settle, test } from '../harness.js';

needs_display();

const output = { connector: 'DP-1', make: '', model: '', description: '' };

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */

/**
 * One bar's content for `output`, as a tree: the centre box's start, center and end children.
 *
 * @param {import('lunebar:/lunebar/runtime/config.js').BarConfig} options one bar's config
 */
function build(options) {
    const [spec] = bar_specs({ main: options });
    const { widget } = build_content(spec, output);
    return () => host.inspect(widget.id);
}

/** @param {Tree} t */
const has = (t, /** @type {string} */ c) => t.classes.includes(c);

test('sections are the centre box’s boxes, their children modules', () => {
    const content = build({ left: ['a', w.label('b')], center: ['c'] });
    const [left, center, right] = content().children;
    // `horizontal` is GTK's own orientation class.
    const own = (/** @type {Tree} */ s) => s.classes.filter((c) => c !== 'horizontal');
    assert_eq([left, center, right].map(own), [['left'], ['center'], ['right']]);
    assert_eq(left.children.map((c) => c.text).join(), 'a,b');
    assert_eq(
        left.children.every((c) => has(c, 'module')),
        true,
    );
    assert_eq(right.children.length, 0);
});

test('a group in a group is a bar layer; a group in a module is a plain row', () => {
    const content = build({
        left: [w.group([w.group(['a']), 'b']), w.row([w.group(['c'])])],
    });
    const [outer, row] = content().children[0].children;
    const [inner, b] = outer.children;
    assert_eq(
        [has(inner, 'module'), has(inner.children[0], 'module'), has(b, 'module')],
        [false, true, true],
    );
    const [plain] = row.children;
    assert_eq(
        [has(row, 'module'), has(plain, 'group'), has(plain.children[0], 'module')],
        [true, true, false],
    );
});

test('the centre box is .bar_root, the zone base.css scopes bar layout to', () => {
    const content = build({ left: ['a'] });
    assert_eq([content().type, has(content(), 'bar_root')], ['GtkCenterBox', true]);
});

test('components get the output and the bar’s name', () => {
    const content = build({ center: [({ output, bar }) => `${bar} on ${output.connector}`] });
    assert_eq(content().children[1].children[0].text, 'main on DP-1');
});

test('dynamic children become modules when they appear', async () => {
    const shown = state(false);
    const content = build({ right: [w.show(shown, 'late')] });
    assert_eq(content().children[2].children.length, 0);
    shown.set(true);
    await settle();
    const [late] = content().children[2].children;
    assert_eq(late.text, 'late');
    assert_eq(has(late, 'module'), true);
});

test('a selected module is .module.selected, a clickable one .module.clickable', async () => {
    const on = state(true);
    const content = build({ left: [w.toggle(on, { label: 'x' })] });
    const toggle = () => content().children[0].children[0];
    assert_eq(
        ['module', 'selected', 'clickable'].map((c) => has(toggle(), c)),
        [true, true, true],
    );
    on.set(false);
    await settle();
    assert_eq(has(toggle(), 'selected'), false);
});

test('a group’s children are modules, and the group isn’t', () => {
    const content = build({
        left: [w.group(['a', w.label('b')], { gap: 'md', class: 'pill' }), 'c'],
    });
    const [group, c] = content().children[0].children;
    assert_eq([has(group, 'group'), has(group, 'pill'), has(group, 'module')], [true, true, false]);
    assert_eq(group.children.map((x) => x.text).join(), 'a,b');
    assert_eq(
        group.children.every((x) => has(x, 'module')),
        true,
    );
    assert_eq(has(c, 'module'), true);
});

test('a group hides while none of its children is visible', async () => {
    const a = state(true);
    const b = state(false);
    const items = state(['x']);
    const content = build({
        left: [
            w.group([w.label('a', { visible: a }), w.label('b', { visible: b })]),
            w.group([w.each(items, (/** @type {string} */ i) => w.label(i))]),
        ],
    });
    const groups = () => content().children[0].children;
    assert_eq(groups()[0].visible, true);
    a.set(false);
    await settle();
    assert_eq(groups()[0].visible, false);
    b.set(true);
    await settle();
    assert_eq(groups()[0].visible, true);
    assert_eq(groups()[1].visible, true);
    items.set([]);
    await settle();
    assert_eq(groups()[1].visible, false);
    items.set(['y']);
    await settle();
    assert_eq(groups()[1].visible, true);
});

test('a group’s visible prop hides it whatever its children', async () => {
    const wanted = state(false);
    const content = build({ left: [w.group(['a'], { visible: wanted })] });
    assert_eq(content().children[0].children[0].visible, false);
    wanted.set(true);
    await settle();
    assert_eq(content().children[0].children[0].visible, true);
});

test('each output gets its own widgets, freed with its content', () => {
    let cleaned = 0;
    const [spec] = bar_specs({
        main: {
            center: [
                () => {
                    on_cleanup(() => cleaned++);
                    return 'x';
                },
            ],
        },
    });
    const before = host.handle_counts().widgets ?? 0;
    const a = build_content(spec, output);
    const b = build_content(spec, { ...output, connector: 'DP-2' });
    assert_eq(a.widget.id === b.widget.id, false);
    a.owner.dispose();
    assert_eq(cleaned, 1, 'the removed content’s owner only');
    b.owner.dispose();
    assert_eq(cleaned, 2);
    assert_eq(host.handle_counts().widgets ?? 0, before, 'every widget handle freed');
});

await run();
