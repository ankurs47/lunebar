// Dropdowns as popovers on their anchors (dropdowns.md): built on each open under an owner freed on
// close, the anchor's `.open` class, and closing when the anchor goes. Each anchor is shown in a
// window of its own, since a popover needs a shown anchor. Needs a display, so it skips (exit 77)
// without one; run it in headless Sway.

import { host } from 'lunebar:/lunebar/core/host.js';
import { dropdowns } from 'lunebar:/lunebar/helpers/dropdowns.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { dropdowns as builtin_dropdowns, dropdown, on_cleanup, state, w } from 'lunebar';
import {
    assert_eq,
    needs_display,
    run,
    settle,
    test,
    test_owner,
    thrown,
    wait,
} from '../harness.js';

needs_display();

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */
/** @typedef {import('lunebar:/lunebar/widgets/runtime/dropdown.js').Handle} Handle */

const output = { connector: 'DP-1', make: '', model: '', description: '' };

/**
 * `child` built as on a bar on DP-1 under an owner of its own, shown in a window; resolves once
 * the window is shown. The window closes with the test's owner.
 *
 * @param {any} child
 */
async function mount(child) {
    const owner = new Owner(test_owner());
    const widget = build(child, new Mount({ output, bar: 'main', position: 'top', owner }));
    const window = host.test_window(widget.id);
    test_owner().on_cleanup(() => host.free(window));
    for (let i = 0; i < 100 && !widget.geometry(); i++) await wait(20);
    if (!widget.geometry()) throw new Error('the test window never showed');
    return { widget, owner, tree: () => host.inspect(widget.id) };
}

/**
 * The anchor's popover, if it has one.
 *
 * @param {Tree} anchor
 */
const popover = (anchor) => anchor.children.find((c) => c.type === 'GtkPopover');

/**
 * Every label's text under `t`, but empty ones (GTK's own).
 *
 * @param {Tree} t
 * @returns {string[]}
 */
const texts = (t) => [...(t.text ? [t.text] : []), ...t.children.flatMap(texts)];

/** @param {Tree} t */
const is_open = (t) => t.classes.includes('open');

test('a text or icon anchor is held in a box, which a popover resizes on', async () => {
    const icon = await mount(w.icon('x', { name: 'gear', dropdown: () => w.label('in') }));
    const t = icon.tree();
    assert_eq(
        [t.type, t.classes.includes('anchor'), t.classes.includes('gear')],
        ['GtkBox', true, true],
    );
    assert_eq(t.children[0].type, 'GtkImage');
    dropdown.open('gear');
    assert_eq(popover(icon.tree())?.visible, true, 'the popover hangs from the box');
    dropdown.close();
    const row = await mount(w.row([w.label('r')], { dropdown: () => w.label('in') }));
    assert_eq([row.tree().type, row.tree().classes.includes('anchor')], ['GtkBox', false]);
    assert_eq((await mount(w.icon('x'))).tree().type, 'GtkImage', 'no dropdown, no box');
});

test('nothing is built until it opens, and each open builds afresh', async () => {
    let builds = 0;
    const { widget, tree } = await mount(
        w.button('x', {
            name: 'clock',
            dropdown: () => {
                builds++;
                return w.label(`open ${builds}`);
            },
        }),
    );
    assert_eq([builds, popover(tree())], [0, undefined]);
    assert_eq(tree().classes.includes('clickable'), true);
    assert_eq(tree().classes.includes('button'), true, 'the stable component class');
    widget.emit('clicked');
    const shown = popover(tree());
    assert_eq(shown?.classes.includes('dropdown'), true);
    assert_eq(shown?.classes.includes('clock'), true);
    assert_eq(shown?.visible, true);
    assert_eq(texts(tree()), ['x', 'open 1']);
    assert_eq([is_open(tree()), dropdown.current.get()], [true, 'clock']);
    widget.emit('clicked');
    assert_eq([popover(tree()), is_open(tree())], [undefined, false]);
    assert_eq(dropdown.current.get(), null);
    dropdown.open('clock');
    assert_eq(texts(tree()), ['x', 'open 2']);
    dropdown.close();
});

test('the content sits in a scrolled window; options set the popover', async () => {
    const { tree } = await mount(
        w.label('x', {
            name: 'mixer',
            dropdown: w.dropdown(() => ['a', 'b'], { arrow: true, class: 'wide' }),
        }),
    );
    dropdown.open('mixer');
    const shown = /** @type {Tree} */ (popover(tree()));
    assert_eq(shown.classes.includes('wide'), true);
    const scroll = JSON.stringify(shown).includes('dropdown_scroll');
    assert_eq(scroll, true, 'a scrolled window with .dropdown_scroll');
    assert_eq(texts(shown), ['a', 'b']);
    dropdown.close();
});

test('the content root has .dropdown_root, one child or several', async () => {
    const roots = (/** @type {unknown} */ t) =>
        (JSON.stringify(t) ?? '').split('"dropdown_root"').length - 1;
    const one = await mount(w.label('x', { name: 'one', dropdown: () => w.label('a') }));
    const two = await mount(w.label('x', { name: 'two', dropdown: () => ['a', 'b'] }));
    dropdown.open('one');
    assert_eq(roots(popover(one.tree())), 1, 'one child');
    dropdown.open('two');
    assert_eq(roots(popover(two.tree())), 1, 'several');
    dropdown.close();
});

test('a dropdown has none of the bar zone’s classes', async () => {
    const { tree } = await mount(
        w.label('x', { name: 'zones', dropdown: () => w.group(['a', 'b']) }),
    );
    dropdown.open('zones');
    const shown = JSON.stringify(popover(tree())) ?? '';
    assert_eq([shown.includes('"bar_root"'), shown.includes('"module"')], [false, false]);
    dropdown.close();
});

test('closing frees what the content made, its subscriptions included', async () => {
    const s = state('a');
    let cleaned = 0;
    const { tree } = await mount(
        w.button('x', {
            name: 'clock',
            dropdown: () => {
                on_cleanup(() => cleaned++);
                return w.label(s);
            },
        }),
    );
    const before = host.handle_counts();
    dropdown.open('clock');
    s.set('b');
    await settle();
    assert_eq(texts(tree()), ['x', 'b']);
    dropdown.close();
    assert_eq(cleaned, 1);
    assert_eq(host.handle_counts(), before, 'every handle the open made is freed');
});

test('dd.close() closes it, and opening another closes the first', async () => {
    /** @type {Handle | null} */
    let handle = null;
    const a = await mount(
        w.button('a', {
            name: 'a',
            dropdown: (/** @type {Handle} */ dd) => {
                handle = dd;
                return 'in a';
            },
        }),
    );
    const b = await mount(w.button('b', { name: 'b', dropdown: () => 'in b' }));
    dropdown.open('a');
    const dd = /** @type {Handle} */ (/** @type {unknown} */ (handle));
    assert_eq([dd.bar, dd.output.connector], ['main', 'DP-1']);
    dropdown.open('b');
    assert_eq([popover(a.tree()), popover(b.tree()) !== undefined], [undefined, true]);
    assert_eq([is_open(a.tree()), is_open(b.tree())], [false, true]);
    dropdown.open('a');
    dd.close();
    assert_eq([popover(a.tree()), dropdown.current.get()], [undefined, null]);
});

test('a content function that closes it or builds nothing leaves it closed', async () => {
    const a = await mount(
        w.button('x', { name: 'quick', dropdown: (/** @type {Handle} */ dd) => dd.close() }),
    );
    dropdown.open('quick');
    assert_eq(
        [popover(a.tree()), is_open(a.tree()), dropdown.current.get()],
        [undefined, false, null],
    );
});

test('an anchor hidden while its dropdown is open stays until it closes', async () => {
    const shown = state(true);
    const a = await mount(w.button('x', { name: 'gone', visible: shown, dropdown: () => 'in' }));
    dropdown.open('gone');
    shown.set(false);
    await settle();
    assert_eq([a.tree().visible, popover(a.tree())?.visible], [true, true], 'still open');
    shown.set(true);
    await settle();
    shown.set(false);
    await settle();
    dropdown.close();
    assert_eq([a.tree().visible, dropdown.current.get()], [false, null], 'hidden once closed');
});

test('a w.group with a dropdown: visible, its children and the open dropdown compose', async () => {
    const shown = state(true);
    const child = state(true);
    const g = await mount(
        w.group([w.label('x', { visible: child })], {
            name: 'grouped',
            visible: shown,
            dropdown: () => 'in',
        }),
    );
    assert_eq(g.tree().visible, true);
    child.set(false);
    await settle();
    assert_eq(g.tree().visible, false, 'hidden while no child is visible');
    child.set(true);
    shown.set(false);
    await settle();
    assert_eq(g.tree().visible, false, 'hidden by its own visible, children or not');
    shown.set(true);
    await settle();
    dropdown.open('grouped');
    child.set(false);
    shown.set(false);
    await settle();
    assert_eq([g.tree().visible, popover(g.tree())?.visible], [true, true], 'held while open');
    dropdown.close();
    assert_eq(g.tree().visible, false, 'hidden once closed');
});

test('a label anchor whose text goes null stays while its dropdown is open', async () => {
    const text = state(/** @type {string | null} */ ('x'));
    const a = await mount(w.label(text, { name: 'textless', dropdown: () => 'in' }));
    dropdown.open('textless');
    text.set(null);
    await settle();
    assert_eq([a.tree().visible, popover(a.tree())?.visible], [true, true], 'still open');
    dropdown.close();
    assert_eq([a.tree().visible, dropdown.current.get()], [false, null], 'hidden once closed');
});

test('the dropdown closes and unregisters when its anchor goes', async () => {
    const shown = state(true);
    const a = await mount(w.button('x', { name: 'gone', visible: shown, dropdown: () => 'in' }));
    shown.set(false);
    await settle();
    dropdown.open('gone');
    assert_eq(popover(a.tree()), undefined, "a hidden anchor doesn't open");
    shown.set(true);
    await settle();
    dropdown.open('gone');
    assert_eq(dropdown.current.get(), 'gone');
    a.owner.dispose();
    assert_eq(dropdown.current.get(), null);
    const { message } = thrown(() => dropdowns.open('gone'));
    assert_eq(message.startsWith("no dropdown named 'gone'"), true);
});

test('an anchor that isn’t shown doesn’t open', () => {
    const owner = new Owner(current_owner());
    const widget = build(
        w.button('x', { name: 'hidden', dropdown: () => 'in' }),
        new Mount({ output, bar: 'main', owner }),
    );
    dropdown.open('hidden');
    assert_eq([dropdown.current.get(), host.inspect(widget.id).children.length], [null, 1]);
});

test('button: right leaves the left click to on_click', async () => {
    let left = 0;
    const { widget, tree } = await mount(
        w.button('x', {
            name: 'app',
            on_click: () => left++,
            dropdown: w.dropdown(() => 'menu', { button: 'right' }),
        }),
    );
    widget.emit('clicked');
    assert_eq([left, popover(tree())], [1, undefined]);
});

test('button: none opens only from a handler or by name', async () => {
    let left = 0;
    const { widget, tree } = await mount(
        w.button('x', {
            name: 'quiet',
            on_click: () => left++,
            dropdown: w.dropdown(() => 'menu', { button: 'none' }),
        }),
    );
    widget.emit('clicked');
    assert_eq([left, popover(tree())], [1, undefined], 'the click is on_click');
    dropdown.open('quiet');
    assert_eq(popover(tree())?.visible, true);
    dropdown.close('quiet');
});

test('a handler gets the widget last, to open and close its dropdown', async () => {
    /** @type {any[]} */
    const selves = [];
    const { widget, tree } = await mount(
        w.button('x', {
            on_click: (/** @type {any} */ self) => {
                selves.push(self);
                self.dropdown.open();
            },
            dropdown: w.dropdown(() => 'menu', { button: 'right' }),
        }),
    );
    widget.emit('clicked');
    assert_eq([selves.length, popover(tree())?.visible], [1, true]);
    selves[0].dropdown.close();
    assert_eq(popover(tree()), undefined);
    const plain = await mount(
        w.button('y', { on_click: (/** @type {any} */ s) => selves.push(s) }),
    );
    plain.widget.emit('clicked');
    assert_eq(selves[1].dropdown, null, 'no dropdown');
});

test('a widget as the dropdown is built afresh on each open', async () => {
    const { tree } = await mount(w.button('x', { name: 'menu', dropdown: w.label('in menu') }));
    for (const _ of [1, 2]) {
        dropdown.open('menu');
        assert_eq(texts(tree()), ['x', 'in menu']);
        dropdown.close();
        assert_eq(popover(tree()), undefined);
    }
});

test('content that expands doesn’t stretch its anchor on the bar', async () => {
    // GTK computes a box's expand from all its children, the popover included.
    const { tree } = await mount(
        w.row([w.label('x')], {
            name: 'mixer',
            dropdown: () => w.row([w.label('wide', { hexpand: true })]),
        }),
    );
    dropdown.open('mixer');
    assert_eq(popover(tree())?.visible, true);
    assert_eq(tree().hexpand, false);
    dropdown.close();
});

/**
 * The first node with class `c` under `t`, depth first.
 *
 * @param {Tree | undefined} t
 * @param {string} c
 * @returns {Tree | undefined}
 */
const find = (t, c) =>
    !t ? undefined : t.classes.includes(c) ? t : t.children.map((n) => find(n, c)).find((n) => n);

test('a w.panel root scrolls its body alone: no .dropdown_scroll around it', async () => {
    const { tree } = await mount(
        w.label('x', {
            name: 'panel',
            dropdown: () => w.panel({ title: 'Head', body: ['a'], footer: 'foot' }),
        }),
    );
    dropdown.open('panel');
    const shown = popover(tree());
    assert_eq(find(shown, 'dropdown_scroll'), undefined);
    const scroll = find(shown, 'panel_scroll');
    assert_eq(scroll?.type, 'GtkScrolledWindow');
    assert_eq([find(scroll, 'header'), find(scroll, 'panel_footer')], [undefined, undefined]);
    assert_eq(find(shown, 'dropdown_root') !== undefined, true);
    dropdown.close();
});

test('w.actions in a dropdown closes it through mount.dropdown', async () => {
    let ran = 0;
    const { tree } = await mount(
        w.label('x', {
            name: 'power',
            dropdown: () => w.panel({ body: w.actions([{ label: 'Lock', run: () => ran++ }]) }),
        }),
    );
    dropdown.open('power');
    const line = /** @type {Tree} */ (find(popover(tree()), 'line'));
    host.emit(/** @type {number} */ (line.id), 'clicked', null);
    await settle();
    assert_eq([ran, popover(tree()), dropdown.current.get()], [1, undefined, null]);
});

test("running a notification's action, its default or another, closes the centre", async () => {
    const asked = /** @type {string[]} */ ([]);
    const actions = [
        { key: 'default', label: 'Open' },
        { key: 'reply', label: 'Reply' },
    ];
    const note = { id: 2, app: 'Mail', app_icon: null, summary: 'Hi', body: '', time: null };
    const source = {
        available: state(true),
        dnd: state(false),
        can: state({ panel: true, dnd: true, history: true, dismiss: true, actions: true }),
        history: state([{ ...note, urgency: 'normal', actions, live: true }]),
        dismiss: () => {},
        clear: () => {},
        invoke: (/** @type {number} */ id, /** @type {string} */ key) =>
            void asked.push(`${id} ${key}`),
    };
    const { tree } = await mount(
        w.label('bell', {
            name: 'centre',
            dropdown: () => builtin_dropdowns.notifications({ source }),
        }),
    );
    for (const pick of ['open', 'actions']) {
        dropdown.open('centre');
        await settle();
        const found = /** @type {Tree} */ (find(find(popover(tree()), 'message'), pick));
        const target = pick === 'open' ? found : found.children[0];
        host.emit(/** @type {number} */ (target.id), 'clicked', null);
        await settle();
        assert_eq([popover(tree()), dropdown.current.get()], [undefined, null], pick);
    }
    assert_eq(asked, ['2 default', '2 reply']);
});

await run();
