// Building blueprints into GTK widgets (widgets.md, api.md "Widget syntax"). Needs a display, so
// it skips (exit 77) without one; CI runs it in headless Sway (suite `gtk`).

import Gtk from 'gi://Gtk?version=4.0';
import { current_owner, Owner } from 'resource:///dev/lunebar/js/lunebar/owner.js';
import { build, Mount } from 'resource:///dev/lunebar/js/lunebar/widgets/mount.js';
import { on_cleanup, state, w } from 'lunebar';
import System from 'system';
import { assert_eq, run, settle, test } from './harness.js';

if (!Gtk.init_check()) System.exit(77);

/**
 * `child` built for a mount under an owner of the running test.
 *
 * @param {any} child
 * @param {object} [context]
 */
function mount(child, context = {}) {
    return build(child, new Mount({ ...context, owner: new Owner(current_owner()) }));
}

/** @param {Gtk.Widget} widget */
function children(widget) {
    const out = [];
    for (let c = widget.get_first_child(); c; c = c.get_next_sibling()) out.push(c);
    return out;
}

/** The texts of a box's labels, in order. @param {Gtk.Widget} box */
function texts(box) {
    return children(box).map((c) => /** @type {Gtk.Label} */ (c).get_text());
}

test('a label follows its signal, once per flush', async () => {
    const s = state('a');
    const label = /** @type {Gtk.Label} */ (
        mount(w.label({ text: s.map((x) => x.toUpperCase()) }))
    );
    assert_eq(label.get_text(), 'A');
    s.set('b');
    assert_eq(label.get_text(), 'A', 'before the flush');
    await settle();
    assert_eq(label.get_text(), 'B');
});

test('children: strings, numbers and signals become labels', async () => {
    const n = state(1);
    const row = mount(w.row(['x', 2, n]));
    assert_eq(row instanceof Gtk.Box && row.get_orientation(), Gtk.Orientation.HORIZONTAL);
    assert_eq(texts(row), ['x', '2', '1']);
    n.set(5);
    await settle();
    assert_eq(texts(row), ['x', '2', '5']);
});

test('class, name and id: reactive classes replace the ones they added', async () => {
    const c = state('warning');
    const label = mount(w.label({ text: 'x', name: 'cpu', id: 'main', class: c }));
    assert_eq(label.get_css_classes().sort(), ['cpu', 'warning']);
    assert_eq(label.get_name(), 'main');
    c.set('critical blink');
    await settle();
    assert_eq(label.get_css_classes().sort(), ['blink', 'cpu', 'critical']);
});

test('common props: visible, tooltip, sensitive, packing', () => {
    const label = mount(
        w.label({
            text: 'x',
            visible: false,
            tooltip: '<b>t</b>',
            sensitive: false,
            hexpand: true,
            halign: 'end',
        }),
    );
    assert_eq(label.get_visible(), false);
    assert_eq(label.get_tooltip_markup(), '<b>t</b>');
    assert_eq(label.get_sensitive(), false);
    assert_eq(label.get_hexpand(), true);
    assert_eq(label.get_halign(), Gtk.Align.END);
});

test('a reactive value of the wrong type is not applied; the last one stays', async () => {
    const s = state(4);
    const row = /** @type {Gtk.Box} */ (mount(w.row({ spacing: s })));
    s.set(/** @type {any} */ ('8px'));
    await settle();
    assert_eq(row.get_spacing(), 4);
});

test('a button: label and icon, on_click from clicked, and the clickable class', () => {
    let clicks = 0;
    const button = /** @type {Gtk.Button} */ (
        mount(w.button({ label: 'Go', icon: 'go-next-symbolic', on_click: () => clicks++ }))
    );
    button.emit('clicked');
    assert_eq(clicks, 1);
    assert_eq(button.has_css_class('clickable'), true);
    const box = /** @type {Gtk.Widget} */ (button.get_child());
    assert_eq(
        children(box).map((c) => c.constructor.name),
        ['Gtk_Image', 'Gtk_Label'],
    );
});

test('a button with one child', () => {
    const button = /** @type {Gtk.Button} */ (mount(w.button({}, [w.icon('go-next-symbolic')])));
    assert_eq(button.get_child() instanceof Gtk.Image, true);
});

test('components are called once per mount with its context and owner', () => {
    let disposed = 0;
    const counter = (/** @type {{ bar: string }} */ { bar }) => {
        on_cleanup(() => disposed++);
        return `${bar}`;
    };
    const blueprint = w.row([counter]);
    const owner = new Owner(current_owner());
    const a = build(blueprint, new Mount({ bar: 'main', owner }));
    const b = mount(blueprint, { bar: 'side' });
    assert_eq([texts(a), texts(b)], [['main'], ['side']]);
    owner.dispose();
    assert_eq(disposed, 1);
});

test('w.each keeps rows by key, moves them and drops the rest', async () => {
    const items = state([
        { id: 1, t: 'a' },
        { id: 2, t: 'b' },
    ]);
    let made = 0;
    let dropped = 0;
    const row = (/** @type {any} */ item) => {
        made++;
        on_cleanup(() => dropped++);
        return w.label({ text: item.map((/** @type {any} */ x) => x.t) });
    };
    const box = mount(w.row(['<', w.each({ items, row }), '>']));
    assert_eq(texts(box), ['<', 'a', 'b', '>']);
    const first = children(box)[1];
    items.set([
        { id: 3, t: 'c' },
        { id: 1, t: 'A' },
    ]);
    await settle();
    assert_eq(texts(box), ['<', 'c', 'A', '>']);
    assert_eq(children(box)[2] === first, true, 'the row with id 1 is the same widget');
    assert_eq([made, dropped], [3, 1]);
});

test('w.each: strings are their own keys; a key function', async () => {
    const names = state(['x', 'y']);
    const box = mount(w.column([w.each({ items: names, row: (/** @type {string} */ n) => n })]));
    names.set(['y', 'z', 'x']);
    await settle();
    assert_eq(texts(box), ['y', 'z', 'x']);
    const objs = state([{ k: 'a' }]);
    const keyed = mount(
        w.column([
            w.each({
                items: objs,
                key: (/** @type {any} */ o) => o.k,
                row: (/** @type {any} */ o) => o.map((/** @type {any} */ x) => x.k),
            }),
        ]),
    );
    assert_eq(texts(keyed), ['a']);
});

test('w.show builds a branch only while chosen and disposes it after', async () => {
    const on = state(true);
    let disposed = 0;
    const child = () => {
        on_cleanup(() => disposed++);
        return 'on';
    };
    const box = mount(w.row(['[', w.show({ when: on, child, fallback: () => 'off' }), ']']));
    assert_eq(texts(box), ['[', 'on', ']']);
    on.set(false);
    await settle();
    assert_eq(texts(box), ['[', 'off', ']']);
    assert_eq(disposed, 1);
});

test('w.show rebuilds only when truthiness changes', async () => {
    const n = state(1);
    let built = 0;
    const child = () => {
        built++;
        return 'x';
    };
    mount(w.show({ when: n, child }));
    n.set(2);
    await settle();
    assert_eq(built, 1);
});

test('w.match picks a case by value, else the default', async () => {
    const v = state('a');
    const box = mount(
        w.match({ value: v, cases: { a: () => 'A', b: () => 'B' }, default: () => '?' }),
    );
    assert_eq(texts(box), ['A']);
    v.set('b');
    await settle();
    assert_eq(texts(box), ['B']);
    v.set('c');
    await settle();
    assert_eq(texts(box), ['?']);
});

test('an image takes a path relative to the config folder', () => {
    const picture = /** @type {Gtk.Picture} */ (
        mount(w.image({ src: 'harness.js', fit: 'cover' }))
    );
    assert_eq(picture.get_file()?.get_basename(), 'harness.js');
    assert_eq(picture.get_content_fit(), Gtk.ContentFit.COVER);
});

await run();
