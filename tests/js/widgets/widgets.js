// Building blueprints into GTK widgets (widgets.md, api.md "Widget syntax"). Needs a display, so
// it skips (exit 77) without one; run it in headless Sway: `tools/bench/run.sh cargo test --test js`.
import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { file_of } from 'lunebar:/lunebar/widgets/primitives/image.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { format_tooltip } from 'lunebar:/lunebar/widgets/runtime/tooltip.js';
import { on_cleanup, state, w } from 'lunebar';
import {
    assert_eq,
    live,
    needs_display,
    run,
    settle,
    test,
    thrown,
    until,
    wait,
} from '../harness.js';

needs_display();

/**
 * @typedef {{ type: string, classes: string[], visible: boolean, text: string | null,
 *   children: Tree[] }} Tree
 */

/**
 * `child` built for a mount under an owner of the running test.
 *
 * @param {any} child
 * @param {object} [context]
 * @returns {import('lunebar:/lunebar/widgets/runtime/widget.js').Widget}
 */
function mount(child, context = {}) {
    return build(child, new Mount({ ...context, owner: new Owner(current_owner()) }));
}

/**
 * @param {import('lunebar:/lunebar/widgets/runtime/widget.js').Widget} widget
 * @returns {Tree}
 */
function tree(widget) {
    return host.inspect(widget.id);
}

/**
 * The texts of a box's labels, in order.
 *
 * @param {import('lunebar:/lunebar/widgets/runtime/widget.js').Widget | Tree} box
 */
function texts(box) {
    const t = 'id' in box ? tree(box) : box;
    return t.children.map((c) => c.text);
}

test('a label follows its signal, once per flush', async () => {
    const s = state('a');
    const label = mount(w.label(s.map((x) => x.toUpperCase())));
    assert_eq(label.get('label'), 'A');
    s.set('b');
    assert_eq(label.get('label'), 'A', 'before the flush');
    await settle();
    assert_eq(label.get('label'), 'B');
});

test('children: strings, numbers and signals become labels', async () => {
    const n = state(1);
    const row = mount(w.row(['x', 2, n]));
    assert_eq([tree(row).type, row.get('orientation')], ['GtkBox', 'horizontal']);
    assert_eq(texts(row), ['x', '2', '1']);
    n.set(5);
    await settle();
    assert_eq(texts(row), ['x', '2', '5']);
});

test("a signal child hides while pending, null, false or ''; 0 shows", async () => {
    const s = state();
    const row = mount(w.row([s]));
    const shown = () => tree(row).children[0].visible;
    /** @type {unknown[]} */
    const seen = [shown()];
    for (const v of [null, false, '', 0, 'x']) {
        s.set(v);
        await settle();
        seen.push(shown());
    }
    assert_eq(seen, [false, false, false, false, true, true]);
    assert_eq(texts(row), ['x']);
});

test('class takes a list of strings, signals, functions and conditions', async () => {
    const trend = state('up');
    const problem = state(false);
    const label = mount(w.label('x', { class: ['card', trend, () => 'live', { problem }] }));
    assert_eq(tree(label).classes.sort(), ['card', 'live', 'up']);
    trend.set('down');
    problem.set(true);
    await settle();
    assert_eq(tree(label).classes.sort(), ['card', 'down', 'live', 'problem']);
});

test('class, name and id: reactive classes replace the ones they added', async () => {
    const c = state('warning');
    const label = mount(w.label('x', { name: 'cpu', id: 'main', class: c }));
    assert_eq(tree(label).classes.sort(), ['cpu', 'warning']);
    assert_eq(label.get('name'), 'main');
    c.set('critical blink');
    await settle();
    assert_eq(tree(label).classes.sort(), ['blink', 'cpu', 'critical']);
});

test('class as an object: each class follows its own condition', async () => {
    const low = state(true);
    const label = mount(
        w.label('x', { class: { critical: low, charging: false, on: () => !low.get() } }),
    );
    assert_eq(tree(label).classes.sort(), ['critical']);
    low.set(false);
    await settle();
    assert_eq(tree(label).classes.sort(), ['on']);
});

test('markup: true reads the text as Pango markup', () => {
    const label = mount(w.label('<b>x</b>', { markup: true }));
    assert_eq([tree(label).text, label.get('use_markup')], ['x', true]);
});

test('common props: visible, tooltip, sensitive, packing', () => {
    const label = mount(
        w.label('x', {
            visible: false,
            tooltip: 'AT&T <5G>',
            sensitive: false,
            hexpand: true,
            halign: 'end',
        }),
    );
    assert_eq(
        ['visible', 'tooltip_text', 'sensitive', 'hexpand', 'halign'].map((p) => label.get(p)),
        [false, 'AT&T <5G>', false, true, 'end'],
    );
});

test('tooltip is plain text, tooltip_markup markup; not both', () => {
    const label = mount(w.label('x', { tooltip_markup: '<b>t</b>' }));
    assert_eq([label.get('tooltip_markup'), label.get('tooltip_text')], ['<b>t</b>', 't']);
    assert_eq(
        thrown(() => w.label('x', { tooltip: 'a', tooltip_markup: 'b' })).message,
        "w.label: 'tooltip' is plain text, 'tooltip_markup' markup: give one",
    );
});

test('a structured tooltip: title only, title and detail, hints in a fixed order', () => {
    assert_eq(format_tooltip({ title: 'Volume' }), 'Volume');
    assert_eq(format_tooltip({ title: 'Volume', detail: () => '40%' }), 'Volume · 40%');
    assert_eq(format_tooltip({ title: null, detail: '' }), null);
    const hints = { scroll: 'adjust volume', middle_click: 'mute', click: 'open mixer' };
    assert_eq(
        format_tooltip({ title: 'Volume', hints }),
        'Volume\nClick to open mixer · middle-click to mute · scroll to adjust volume',
    );
    assert_eq(
        format_tooltip({ hints: { right_click: 'see its menu' } }),
        'Right-click to see its menu',
    );
    assert_eq(format_tooltip({ hints: { click: null } }), null);
});

test('a structured tooltip follows its signals; a wrong shape is an error at the call', async () => {
    const level = state('40%');
    const label = mount(w.label('x', { tooltip: { title: 'Volume', detail: level } }));
    assert_eq(label.get('tooltip_text'), 'Volume · 40%');
    level.set('50%');
    await settle();
    assert_eq(label.get('tooltip_text'), 'Volume · 50%');
    const muted = state(false);
    const hint = () => ({ title: 'Volume', detail: muted.get() ? 'muted' : null });
    const given = mount(w.label('x', { tooltip: hint }));
    assert_eq(given.get('tooltip_text'), 'Volume');
    muted.set(true);
    await settle();
    assert_eq(given.get('tooltip_text'), 'Volume · muted');
    const message = thrown(() => w.label('x', { tooltip: { subtitle: 'x' } })).message;
    assert_eq(message.includes("not 'subtitle'"), true, message);
    const hover = thrown(() => w.label('x', { tooltip: { hints: { hover: 'x' } } })).message;
    assert_eq(hover.includes("not 'hover'"), true, hover);
    const proto = thrown(() => w.label('x', { tooltip: { hints: { toString: 'x' } } })).message;
    assert_eq(proto.includes("not 'toString'"), true, proto);
});

test("boxes take the theme's spacing by class, or a gap step's class", () => {
    const classes = (/** @type {any} */ child) => tree(mount(child)).classes;
    assert_eq(classes(w.row([])).includes('row'), true);
    assert_eq(classes(w.column([])).includes('column'), true);
    assert_eq(
        classes(w.row([])).filter((c) => c.startsWith('gap-')),
        [],
    );
    assert_eq(classes(w.row([], { gap: 'sm' })).includes('gap-sm'), true);
    assert_eq(classes(w.group([w.label('x')], { gap: 'none' })).includes('gap-none'), true);
    assert_eq(classes(w.grid([], { gap: 'lg' })).includes('gap-lg'), true);
});

test('a reactive gap swaps its class; null leaves the default; GTK spacing stays 0', async () => {
    const g = state(/** @type {'xs' | 'md' | null} */ ('xs'));
    const widget = mount(w.column([], { gap: g }));
    const gaps = () => tree(widget).classes.filter((c) => c.startsWith('gap-'));
    assert_eq(gaps(), ['gap-xs']);
    g.set('md');
    await settle();
    assert_eq(gaps(), ['gap-md']);
    g.set(null);
    await settle();
    assert_eq([gaps(), widget.get('spacing')], [[], 0]);
});

test('an undefined gap leaves the default, as the closed-set props do', async () => {
    // A signal giving undefined, as a pending one reads.
    const g = state(/** @type {any} */ ('sm'));
    const widget = mount(w.row([], { gap: g }));
    const gaps = () => tree(widget).classes.filter((c) => c.startsWith('gap-'));
    assert_eq(gaps(), ['gap-sm']);
    g.set(undefined);
    await settle();
    assert_eq(gaps(), []);
});

test('a reactive value of the wrong type is not applied; the last one stays', async () => {
    // Any string, so a wrong one can be set.
    const s = state(/** @type {any} */ ('sm'));
    const row = mount(w.row([], { gap: s }));
    s.set('8px');
    await settle();
    assert_eq(tree(row).classes.includes('gap-sm'), true);
});

test("a label without text hides, unless given visible; '' shows", async () => {
    const shown = (/** @type {any} */ child) => tree(mount(child)).visible;
    assert_eq(shown(w.label(null)), false);
    assert_eq(shown(w.label(undefined)), false);
    assert_eq(shown(w.label('')), true);
    assert_eq(shown(w.label(null, { visible: true })), true);
    const s = state(/** @type {string | null} */ (null));
    const label = mount(w.label(s));
    /** @type {boolean[]} */
    const seen = [tree(label).visible];
    for (const v of ['x', null]) {
        s.set(v);
        await settle();
        seen.push(tree(label).visible);
    }
    assert_eq(seen, [false, true, false]);
});

test('a button: several children in a row, on_click from clicked, the clickable class', () => {
    let clicks = 0;
    const button = mount(
        w.button([w.icon('go-next-symbolic'), 'Go'], { on_click: () => clicks++ }),
    );
    button.emit('clicked');
    assert_eq(clicks, 1);
    const t = tree(button);
    assert_eq(t.classes.includes('clickable'), true);
    assert_eq(
        t.children[0].children.map((c) => c.type),
        ['GtkImage', 'GtkLabel'],
    );
});

test('a button with one child', () => {
    const on_click = () => {};
    const button = mount(w.button(w.icon('go-next-symbolic'), { on_click }));
    assert_eq(tree(button).children[0].type, 'GtkImage');
    const text = mount(w.button('Go', { on_click }));
    assert_eq(tree(text).children[0].text, 'Go');
});

test('clickable: a primary click, not on_scroll or a middle or right click alone', () => {
    const clickable = (/** @type {any} */ bp) => tree(mount(bp)).classes.includes('clickable');
    const fn = () => {};
    assert_eq(
        [
            clickable(w.row(['x'], { on_middle_click: fn })),
            clickable(w.row(['x'], { on_right_click: fn })),
            clickable(w.row(['x'], { dropdown: w.dropdown(() => 'y', { button: 'middle' }) })),
            clickable(w.row(['x'], { on_scroll: fn })),
            clickable(w.row(['x'], { on_click: fn })),
            clickable(w.row(['x'], { on_click: fn, on_scroll: fn })),
            clickable(w.button('x', { dropdown: () => 'y' })),
        ],
        [false, false, false, false, true, true, true],
    );
});

test('an icon button: a centred square button around its icon', () => {
    let clicks = 0;
    const button = mount(w.icon_button('window-close-symbolic', { on_click: () => clicks++ }));
    const t = tree(button);
    assert_eq(t.type, 'GtkButton');
    assert_eq(
        ['button', 'icon_button', 'clickable'].every((c) => t.classes.includes(c)),
        true,
    );
    assert_eq([button.get('valign'), button.get('halign')], ['center', 'center']);
    assert_eq(t.children[0].type, 'GtkImage');
    button.emit('clicked');
    assert_eq(clicks, 1);
    const start = mount(
        w.icon_button('window-close-symbolic', { on_click: () => {}, valign: 'start' }),
    );
    assert_eq(start.get('valign'), 'start', 'a given valign wins');
});

test('confirm: the first click arms, a second runs on_click, the timeout disarms', async () => {
    let clicks = 0;
    const button = mount(
        w.button('Forget', {
            confirm: { prompt: 'Sure?', timeout: '80ms' },
            tooltip: 'Forget it',
            on_click: () => clicks++,
        }),
    );
    const armed = () => tree(button).classes.includes('armed');
    button.emit('clicked');
    await settle();
    assert_eq([armed(), clicks, button.get('tooltip_text')], [true, 0, 'Sure?']);
    button.emit('clicked');
    await settle();
    assert_eq([armed(), clicks, button.get('tooltip_text')], [false, 1, 'Forget it']);
    button.emit('clicked');
    await settle();
    await wait(120);
    await settle();
    assert_eq([armed(), clicks], [false, 1], 'the timeout disarmed it');
    button.emit('clicked');
    await settle();
    assert_eq([armed(), clicks], [true, 1], 'a click arms it again');
});

test('confirm: the prompt holds the tooltip while armed; its markup and latest value come back', async () => {
    const tip = state('one');
    const plain = mount(w.button('x', { confirm: true, tooltip: tip, on_click: () => {} }));
    plain.emit('clicked');
    await settle();
    tip.set('two');
    await settle();
    assert_eq(plain.get('tooltip_text'), 'Click again to confirm', 'an update waits');
    plain.emit('clicked');
    await settle();
    assert_eq(plain.get('tooltip_text'), 'two', 'the latest value, not the one before arming');
    const marked = mount(
        w.button('x', { confirm: true, tooltip_markup: '<b>Forget</b>', on_click: () => {} }),
    );
    marked.emit('clicked');
    await settle();
    assert_eq(marked.get('tooltip_text'), 'Click again to confirm');
    marked.emit('clicked');
    await settle();
    assert_eq(marked.get('tooltip_markup'), '<b>Forget</b>');
});

test('a button without a variant is .default_variant; with one, it is not', () => {
    const classes = (/** @type {any} */ bp) => tree(mount(bp)).classes;
    const on_click = () => {};
    assert_eq(classes(w.button('x', { on_click })).includes('default_variant'), true);
    assert_eq(
        classes(w.icon_button('edit-symbolic', { on_click })).includes('default_variant'),
        true,
    );
    assert_eq(
        classes(w.button('x', { variant: 'tinted', on_click })).includes('default_variant'),
        false,
    );
});

test('confirm: the countdown line shows while armed; the owner frees its timers and widgets', async () => {
    const timers = live('timers');
    const widgets = live('widgets');
    const owner = new Owner(current_owner());
    const button = build(
        w.icon_button('window-close-symbolic', { confirm: true, on_click: () => {} }),
        new Mount({ owner }),
    );
    const line = () => tree(button).children[0].children[1].children[0];
    assert_eq(line().visible, false);
    button.emit('clicked');
    await settle();
    assert_eq([line().visible, button.get('tooltip_text')], [true, 'Click again to confirm']);
    assert_eq(live('timers') > timers, true, 'arming ticks');
    owner.dispose();
    assert_eq([live('timers'), live('widgets')], [timers, widgets]);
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
        return w.label(item.t);
    };
    const box = mount(w.row(['<', w.each(items, row), '>']));
    assert_eq(texts(box), ['<', 'a', 'b', '>']);
    items.set([
        { id: 3, t: 'c' },
        { id: 1, t: 'A' },
    ]);
    await settle();
    assert_eq(texts(box), ['<', 'c', 'A', '>']);
    assert_eq([made, dropped], [3, 1], 'the row with id 1 is kept, not rebuilt');
});

test('w.group over a w.each follows its rows, whose listeners outlive each update', async () => {
    const items = state(['a']);
    const a_shown = state(true);
    const row = (/** @type {string} */ t) => w.label(t, { visible: t === 'a' ? a_shown : true });
    const group = mount(w.group([w.each(items, row)]));
    assert_eq(group.get('visible'), true);
    // 'a' is kept across both updates, so its notify::visible listener must outlive them.
    items.set(['a', 'b']);
    await settle();
    items.set(['a']);
    await settle();
    a_shown.set(false);
    await settle();
    assert_eq(group.get('visible'), false, "the kept row's own visibility is followed");
    a_shown.set(true);
    await settle();
    assert_eq(group.get('visible'), true);
});

test('w.each: strings are their own keys; a key function', async () => {
    const names = state(['x', 'y']);
    const box = mount(w.column([w.each(names, (/** @type {string} */ n) => n)]));
    names.set(['y', 'z', 'x']);
    await settle();
    assert_eq(texts(box), ['y', 'z', 'x']);
    const objs = state([{ k: 'a' }]);
    const by_k = (/** @type {any} */ o) => o.k;
    const keyed = mount(w.each(objs, (/** @type {any} */ o) => o.k, { key: by_k }));
    assert_eq(texts(keyed), ['a']);
});

test('w.each: a row gets its fields as signals, then the item signal', async () => {
    const items = state([{ id: 1, title: 'a', n: 1 }]);
    /** @type {any} */
    let whole = null;
    const row = (/** @type {any} */ f, /** @type {any} */ item) => {
        whole = item;
        return w.row([f.title, f.n]);
    };
    const box = mount(w.each(items, row));
    items.set([{ id: 1, title: 'b', n: 2 }]);
    await settle();
    assert_eq(texts(tree(box).children[0]), ['b', '2']);
    assert_eq(whole.get().title, 'b');
});

test('w.show: a child function gets the value fields', async () => {
    const player = state(/** @type {any} */ (null));
    const box = mount(w.show(player, (/** @type {any} */ p) => p.title, 'none'));
    assert_eq(texts(box), ['none']);
    player.set({ title: 'Song' });
    await settle();
    assert_eq(texts(box), ['Song']);
    player.set({ title: 'Next' });
    await settle();
    assert_eq(texts(box), ['Next']);
});

test('w.show builds a branch only while chosen and disposes it after', async () => {
    const on = state(true);
    let disposed = 0;
    const child = () => {
        on_cleanup(() => disposed++);
        return 'on';
    };
    const box = mount(w.row(['[', w.show(on, child, () => 'off'), ']']));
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
    mount(w.show(n, child));
    n.set(2);
    await settle();
    assert_eq(built, 1);
});

test('branches may be children rather than functions', async () => {
    const on = state(false);
    const v = state('a');
    const box = mount(
        w.row([w.show(on, w.label('on'), 'off'), w.match(v, { a: 'A' }, w.label('?'))]),
    );
    assert_eq(texts(box), ['off', 'A']);
    on.set(true);
    v.set('z');
    await settle();
    assert_eq(texts(box), ['on', '?']);
});

test('w.match picks a case by value, else the fallback', async () => {
    const v = state('a');
    const box = mount(w.match(v, { a: () => 'A', b: () => 'B' }, () => '?'));
    assert_eq(texts(box), ['A']);
    v.set('b');
    await settle();
    assert_eq(texts(box), ['B']);
    v.set('c');
    await settle();
    assert_eq(texts(box), ['?']);
});

test('an image takes a path relative to the config folder, decoded off the main thread', async () => {
    const picture = mount(w.image('../pixel.png', { fit: 'cover' }));
    assert_eq(picture.get('content_fit'), 'cover');
    assert_eq(host.picture_shown(picture.id), null, 'nothing before the pool is done');
    await until(() => host.picture_shown(picture.id) === 1);
});

test('an image whose source is cleared shows nothing', async () => {
    const src = state(/** @type {string | null} */ ('../pixel.png'));
    const picture = mount(w.image(src));
    await until(() => host.picture_shown(picture.id) === 1);
    src.set(null);
    await settle();
    assert_eq(host.picture_shown(picture.id), null);
});

test('a load still in flight when the source is cleared or replaced is dropped', async () => {
    const pixel = file_of('../pixel.png');
    const picture = mount(w.image(undefined));
    picture.set('file', pixel);
    picture.set('file', null);
    await wait(200);
    assert_eq(host.picture_shown(picture.id), null, 'cleared');
    picture.set('file', pixel);
    picture.set('file', file_of('missing.png'));
    await wait(200);
    assert_eq(host.picture_shown(picture.id), null, 'replaced by one that fails');
});

test('an image that fails to load stops showing the one before', async () => {
    const picture = mount(w.image('../pixel.png'));
    await until(() => host.picture_shown(picture.id) === 1);
    picture.set('file', file_of('missing.png'));
    await until(() => host.picture_shown(picture.id) === null);
});

test('freeing an image while it loads is harmless', async () => {
    const before = host.handle_counts().widgets ?? 0;
    const owner = new Owner(current_owner());
    build(w.image('../pixel.png'), new Mount({ owner }));
    owner.dispose();
    await wait(200);
    assert_eq(host.handle_counts().widgets ?? 0, before);
});

test('widgets are freed with their owner and leave their parent', async () => {
    const before = host.handle_counts().widgets ?? 0;
    const owner = new Owner(current_owner());
    const box = build(w.row(['a', w.label('b')]), new Mount({ owner }));
    assert_eq(texts(box).length, 2);
    owner.dispose();
    assert_eq(host.handle_counts().widgets ?? 0, before, 'every handle freed');
});

test('w.text adds its role class; the shorthands fix the role', () => {
    assert_eq(tree(mount(w.text('x', { role: 'caption' }))).classes, ['role-caption']);
    assert_eq(tree(mount(w.text('x'))).classes, []);
    assert_eq(tree(mount(w.title('x'))).classes, ['role-title']);
    assert_eq(tree(mount(w.caption('x'))).classes, ['role-caption']);
    assert_eq(tree(mount(w.detail('x'))).classes, ['role-detail']);
    assert_eq(tree(mount(w.note('x'))).classes, ['role-note']);
    assert_eq(tree(mount(w.display('x'))).classes, ['role-display']);
});

test('the closed-set props become `<prop>-<value>` classes, replaced as they change', async () => {
    const tone = state(/** @type {string | null} */ ('danger'));
    const widget = mount(w.text('x', { tone, emphasis: 'muted', size: 'sm' }));
    assert_eq(tree(widget).classes.sort(), ['emphasis-muted', 'size-sm', 'tone-danger', 'toned']);
    tone.set('success');
    await settle();
    assert_eq(tree(widget).classes.sort(), ['emphasis-muted', 'size-sm', 'tone-success', 'toned']);
    tone.set(null);
    await settle();
    assert_eq(tree(widget).classes.sort(), ['emphasis-muted', 'size-sm']);
});

test('a ghost button is .variant-ghost; toned and dimmed, it keeps both classes', () => {
    const button = mount(
        w.button('x', { variant: 'ghost', tone: 'danger', emphasis: 'dim', on_click: () => {} }),
    );
    const classes = tree(button).classes;
    const expected = ['variant-ghost', 'tone-danger', 'toned', 'emphasis-dim', 'clickable'];
    assert_eq(
        expected.every((c) => classes.includes(c)),
        true,
        classes.join(' '),
    );
});

test('a closed-set prop other than tone may turn null, removing its class', async () => {
    const emphasis = state(/** @type {string | null} */ ('muted'));
    const widget = mount(w.text('x', { emphasis }));
    assert_eq(tree(widget).classes, ['emphasis-muted']);
    emphasis.set(null);
    await settle();
    assert_eq(tree(widget).classes, []);
});

await run();
