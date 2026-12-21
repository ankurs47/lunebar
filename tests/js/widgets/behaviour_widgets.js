// Behaviour widgets on a bar (widgets.md, "Behaviour widgets"; #176): what each shows and the
// classes it sets. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { scroll_by } from 'lunebar:/lunebar/widgets/controls/meter.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { icon, state, w } from 'lunebar';
import { assert_eq, needs_display, run, settle, test, thrown } from '../harness.js';

needs_display();

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */

/**
 * `child` built under an owner freed with the test's; returns its tree, re-read on each call.
 * Behaviour widgets insert their widget into their parent, so it's built in a column.
 *
 * @param {any} child
 */
function mount(child) {
    const owner = new Owner(current_owner());
    const column = build(child, new Mount({ owner }));
    return () => host.inspect(column.id).children[0];
}

/** @param {Tree} t @returns {string[]} */
const texts = (t) => (t.visible ? [...(t.text ? [t.text] : []), ...t.children.flatMap(texts)] : []);

/** @param {Tree} t @returns {string[]} */
const types = (t) => t.children.map((c) => c.type);

/** @param {Tree} t @param {string} c */
const has = (t, c) => t.classes.includes(c);

test('a counter hides its count at 0 and is unread above', async () => {
    const n = state(0);
    const tree = mount(w.counter('bell-symbolic', n));
    assert_eq([texts(tree()), has(tree(), 'unread'), has(tree(), 'counter')], [[], false, true]);
    n.set(3);
    await settle();
    assert_eq([texts(tree()), has(tree(), 'unread')], [['3'], true]);
    const hiding = mount(w.counter('bell-symbolic', state(0), { hide_zero: true }));
    assert_eq(hiding().visible, false);
});

test('a meter shows a percent of max, with exclusive level classes', async () => {
    const cpu = state(50);
    const tree = mount(w.meter('cpu-symbolic', cpu, { levels: { warning: 70, critical: 90 } }));
    assert_eq([texts(tree()), has(tree(), 'warning')], [['50%'], false]);
    cpu.set(95);
    await settle();
    assert_eq(
        [texts(tree()), has(tree(), 'warning'), has(tree(), 'critical')],
        [['95%'], false, true],
    );
});

test("a percent meter's value keeps the width of '100%' unless given value_chars", () => {
    const chars = (/** @type {object} */ options) => {
        const value = /** @type {Tree} */ (
            mount(w.meter('cpu-symbolic', 5, options))().children.find((c) => has(c, 'value'))
        );
        return host.get(/** @type {number} */ (value.id), 'width_chars');
    };
    assert_eq([chars({}), chars({ value_chars: 6 }), chars({ format: 'bytes' })], [4, 6, -1]);
});

test('a meter with step scrolls its writable value within 0..max', () => {
    const level = state(/** @type {number | null} */ (47));
    let max = 60;
    const scroll = scroll_by(level, 5, () => max);
    scroll('up');
    assert_eq(level.peek(), 50, 'back onto the step grid');
    for (const _ of [1, 2, 3]) scroll('up');
    assert_eq(level.peek(), 60, 'stops at max');
    max = 65;
    scroll('up');
    assert_eq(level.peek(), 65, 'as max is now');
    level.set(null);
    scroll('down');
    assert_eq(level.peek(), null, 'nothing to step');
    assert_eq(
        thrown(() => w.meter(null, () => 5, { step: 5 })).message,
        "w.meter: 'step' scrolls the value: give a writable signal",
    );
});

test("a meter's max may change: its percent follows", async () => {
    const max = state(100);
    const tree = mount(w.meter(null, 50, { max }));
    assert_eq(texts(tree()), ['50%']);
    max.set(200);
    await settle();
    assert_eq(texts(tree()), ['25%']);
});

test('a meter of a null or pending value shows no text and reaches no level', () => {
    for (const v of [state(/** @type {number | null} */ (null)), state()]) {
        const tree = mount(
            w.meter(null, v, { levels: { warning: 20, critical: 10 }, below: true }),
        );
        assert_eq(
            [texts(tree()), has(tree(), 'warning'), has(tree(), 'critical')],
            [[], false, false],
        );
    }
});

test('format: false leaves a meter its icon and levels, without the text', () => {
    const tree = mount(
        w.meter('cpu-symbolic', state(95), { levels: { critical: 90 }, format: false }),
    );
    assert_eq([texts(tree()), has(tree(), 'critical')], [[], true]);
});

test('a meter formats bytes, and adds a label, a level bar and a graph', () => {
    const used = state(3 * 2 ** 30);
    const tree = mount(
        w.meter(null, used, {
            label: 'Memory',
            max: 8 * 2 ** 30,
            format: 'bytes',
            progress: true,
            graph: 10,
        }),
    );
    assert_eq(texts(tree()), ['Memory', '3.0 GiB']);
    assert_eq(types(tree()).includes('GtkLevelBar'), true);
});

test('a toggle shows its state as an icon and the selected state', async () => {
    const on = state(false);
    const tree = mount(w.toggle(on, { icons: ['off-symbolic', 'on-symbolic'], label: 'VPN' }));
    assert_eq([texts(tree()), has(tree(), 'selected')], [['VPN'], false]);
    on.set(true);
    await settle();
    assert_eq(has(tree(), 'selected'), true);
});

test("a toggle's note is a second line under its label, following its function", async () => {
    const on = state(false);
    const tree = mount(w.toggle(on, { label: 'VPN', note: () => (on.get() ? 'Work' : 'Off') }));
    assert_eq(texts(tree()), ['VPN', 'Off']);
    on.set(true);
    await settle();
    assert_eq(texts(tree()), ['VPN', 'Work']);
});

test('a cycle shows the name of its value, as a class too; hidden while null', async () => {
    const mode = state(/** @type {string | null} */ ('a'));
    const tree = mount(w.cycle(mode, ['a', 'b'], { names: { a: 'Alpha' } }));
    assert_eq([texts(tree()), has(tree(), 'a')], [['Alpha'], true]);
    mode.set('b');
    await settle();
    assert_eq([texts(tree()), has(tree(), 'b'), has(tree(), 'a')], [['b'], true, false]);
    mode.set(null);
    await settle();
    assert_eq(tree().visible, false);
});

test('a cycle with icons and no tones, or with a name from Object.prototype, still mounts', async () => {
    const mode = state(/** @type {string | null} */ ('constructor'));
    const tree = mount(w.cycle(mode, ['constructor', 'b'], { icons: { b: icon.cpu } }));
    assert_eq(texts(tree()), ['constructor']);
    mode.set('b');
    await settle();
    assert_eq(texts(tree()), ['b']);
});

test('actions list their labels and details; a signal of items updates them', async () => {
    /** @type {import('lunebar:/lunebar/widgets/controls/actions.js').Action[]} */
    const init = [{ label: 'Lock', run: ['true'] }];
    const items = state(init);
    const tree = mount(w.actions(items));
    assert_eq(texts(tree()), ['Lock']);
    items.set([...items.peek(), { label: 'top', detail: '12%', run: () => {} }]);
    await settle();
    assert_eq(texts(tree()), ['Lock', 'top', '12%']);
});

test('an action is a w.item; one without an icon or detail leaves no empty slot', () => {
    const tree = mount(
        w.actions([
            { label: 'Lock', run: ['true'] },
            { label: 'top', icon: 'bell', detail: '12%', run: ['true'] },
        ]),
    );
    /** @param {Tree} t @returns {Tree[]} */
    const items = (t) => [...(has(t, 'item') ? [t] : []), ...t.children.flatMap(items)];
    /** The slots that show in an item's row, in order. @param {Tree} t */
    const slots = (t) => {
        const line = t.children[0];
        const content = line.type === 'GtkButton' ? line.children[0] : line;
        return content.children
            .filter((c) => c.visible)
            .map((c) => ['lead', 'titles', 'trailing'].find((k) => has(c, k)));
    };
    const [lock, top] = items(tree());
    assert_eq([lock.children[0].type, slots(lock)], ['GtkButton', ['titles']]);
    assert_eq(slots(top), ['lead', 'titles', 'trailing']);
});

test('a menu is its icon, with its actions as the dropdown', () => {
    const tree = mount(w.menu('system-shutdown-symbolic', [{ label: 'Off', run: ['true'] }]));
    // A box holds the icon: an image can't resize the dropdown it anchors.
    assert_eq(
        [tree().type, tree().children[0].type, has(tree(), 'menu'), has(tree(), 'clickable')],
        ['GtkBox', 'GtkImage', true, true],
    );
});

await run();
