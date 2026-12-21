// Widgets made with `w.define`, the parts and arrays of cells in grids, on a bar (widgets.md,
// "Defining widgets", "Parts"). Needs a display, so it skips (exit 77) without one; run it in
// headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { action, check, derive, effect, on_cleanup, state, w } from 'lunebar';
import { assert_eq, live, needs_display, run, settle, test, thrown } from '../harness.js';

needs_display();

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */

/**
 * `child` built in a column under `owner`; returns its tree, re-read on each call.
 *
 * @param {any} child
 * @param {Owner} [owner]
 */
function mount(child, owner = new Owner(current_owner())) {
    const column = build(child, new Mount({ owner, bar: 'main' }));
    return () => host.inspect(column.id).children[0];
}

/** @param {Tree} t @returns {string[]} */
const texts = (t) => (t.visible ? [...(t.text ? [t.text] : []), ...t.children.flatMap(texts)] : []);

/** @param {Tree} t @param {string} c */
const has = (t, c) => t.classes.includes(c);

/**
 * The first node with class `c`, depth first.
 *
 * @param {Tree} t
 * @param {string} c
 * @returns {Tree | undefined}
 */
const find = (t, c) => (has(t, c) ? t : t.children.map((n) => find(n, c)).find((n) => n));

/**
 * Every node with class `c`, depth first.
 *
 * @param {Tree} t
 * @param {string} c
 * @returns {Tree[]}
 */
const all = (t, c) => [...(has(t, c) ? [t] : []), ...t.children.flatMap((n) => all(n, c))];

/** @param {Tree} t a button JS made */
const click = (t) => host.emit(/** @type {number} */ (t.id), 'clicked', null);

/**
 * The texts of a grid's children, in order.
 *
 * @param {Tree} t
 */
const cells = (t) =>
    t.children
        .filter((c) => c.visible && c.cell)
        .map((c) => [c.cell?.row ?? 0, c.cell?.column ?? 0, c.text])
        .sort(([r1, c1], [r2, c2]) => Number(r1) - Number(r2) || Number(c1) - Number(c2))
        .map(([, , text]) => text);

const badge = w.define('badge', {
    content: [check.string],
    options: { tone: check.one_of('good', 'bad') },
    render([text], { tone }, { bar }) {
        return w.label(`${text} on ${bar}`, { class: tone, tooltip: 'own' });
    },
});

test('a defined widget has its type as a class and default name; given props replace', () => {
    const tree = mount(badge('ok', { tone: 'good', class: 'mine', visible: false }));
    assert_eq(texts({ ...tree(), visible: true }), ['ok on main']);
    assert_eq(
        ['badge', 'good', 'mine'].map((c) => has(tree(), c)),
        [true, true, true],
    );
    assert_eq(tree().visible, false, 'the given visible replaces the root own');
    const named = mount(badge('ok', { name: 'status' }));
    assert_eq([has(named(), 'status'), has(named(), 'badge')], [true, true]);
});

test('a reactive option is checked as it produces values', async () => {
    const tone = state(/** @type {string} */ ('good'));
    // @ts-expect-error: any string, so it can be set to a bad one below
    const tree = mount(badge('ok', { tone }));
    tone.set('loud');
    await settle();
    assert_eq(has(tree(), 'good'), false, 'what the root shows still applies the value');
});

test('a checked reactive option is read when used, once per change, and a function stays one', async () => {
    let reads = 0;
    let unused_reads = 0;
    /** @type {Record<string, any>} */
    let seen = {};
    const probe = w.define('probe', {
        options: { level: check.number, spare: check.number },
        render(_content, options) {
            seen = options;
            return w.label('x');
        },
    });
    const level = state(1);
    mount(
        probe({
            level: () => {
                reads++;
                return level.get();
            },
            spare: () => {
                unused_reads++;
                return 0;
            },
        }),
    );
    assert_eq([typeof seen.level, reads, unused_reads], ['function', 0, 0], 'nothing read yet');
    /** @type {number[]} */
    const sums = [];
    const stop = effect(() => sums.push(seen.level() + seen.level()));
    assert_eq([sums, reads], [[2], 1], 'two reads in one effect check once');
    level.set(2);
    await settle();
    assert_eq([sums, reads, unused_reads], [[2, 4], 2, 0], 'once per change; spare untouched');
    stop();
});

test('a checked reactive option that is a writable signal still writes', () => {
    /** @type {Record<string, any>} */
    let seen = {};
    const probe = w.define('probe_writes', {
        options: { flag: check.boolean, count: check.number, readonly: check.number },
        render(_content, options) {
            seen = options;
            return w.label('x');
        },
    });
    const flag = state(false);
    const count = state(1);
    mount(probe({ flag, count, readonly: derive(() => 1) }));
    seen.flag.set(true);
    assert_eq(flag.peek(), true, 'set');
    seen.flag.toggle();
    assert_eq(flag.peek(), false, 'toggle');
    seen.count.update((/** @type {number} */ n) => n + 1);
    assert_eq([count.peek(), seen.count.get()], [2, 2], 'update; the view reads through');
    assert_eq(typeof seen.readonly.set, 'undefined', 'a read-only signal stays read-only');
});

test('a copy of a blueprint with other props keeps its content and what setup made', () => {
    const shared = { made: true };
    const kept = w.define('kept', {
        content: [check.string],
        options: {},
        setup: () => shared,
        render: () => w.label('x'),
    });
    const bp = kept('a');
    const copy = bp.with_props({ class: 'other' });
    assert_eq(
        [copy.content, copy.shared === shared, copy.props],
        [['a'], true, { class: 'other' }],
    );
});

test('render runs once per mount, under it; freeing the mount drops what it made', () => {
    let renders = 0;
    let freed = 0;
    const counter = w.define('counted', {
        options: {},
        render() {
            renders++;
            const own = state(renders);
            on_cleanup(() => freed++);
            return w.label(() => String(own.get()));
        },
    });
    const bp = counter();
    const widgets = live('widgets');
    const owners = [new Owner(current_owner()), new Owner(current_owner())];
    const trees = owners.map((o) => mount(bp, o));
    assert_eq([renders, ...trees.map((t) => texts(t()))], [2, ['1'], ['2']]);
    for (const o of owners) o.dispose();
    assert_eq(freed, 2);
    assert_eq(live('widgets') <= widgets, true, 'its widgets are freed');
});

test("setup's value is shared by every mount, and freed with the caller's owner", () => {
    let setups = 0;
    let freed = 0;
    const shared = w.define('shared', {
        options: {},
        setup() {
            on_cleanup(() => freed++);
            return state(`setup ${++setups}`);
        },
        render: (
            _,
            _options,
            _context,
            /** @type {import('lunebar:/lunebar/reactive/signal.js').State<string>} */ s,
        ) => w.label(s),
    });
    const caller = new Owner(current_owner());
    const bp = caller.run(() => shared());
    const owners = [new Owner(caller), new Owner(caller)];
    const trees = owners.map((o) => mount(bp, o));
    assert_eq([setups, ...trees.map((t) => texts(t()))], [1, ['setup 1'], ['setup 1']]);
    for (const o of owners) o.dispose();
    assert_eq(freed, 0, 'unmounting keeps it');
    caller.dispose();
    assert_eq(freed, 1);
});

test('a root that builds nothing takes no room; a source stands in for a service', async () => {
    const available = state(false);
    const fake = { percent: state(40), available };
    const gauge = w.define('gauge', {
        options: { source: (v) => (v && typeof v === 'object' ? null : 'a service') },
        fixed: ['source'],
        render(_, { source }) {
            return w.show(source.available, () => w.label(() => `${source.percent.get()}%`));
        },
    });
    const tree = mount(gauge({ source: fake, class: 'x' }));
    assert_eq([tree().visible, has(tree(), 'gauge'), has(tree(), 'x')], [false, true, true]);
    available.set(true);
    await settle();
    assert_eq([tree().visible, texts(tree())], [true, ['40%']]);
});

test('header: icon, title over subtitle, a pill chip, trailing', async () => {
    const pill = state(/** @type {string | number} */ ('Connected'));
    const tree = mount(
        w.header('Wi-Fi', {
            subtitle: 'home',
            icon: 'network-wireless-symbolic',
            pill,
            trailing: w.label('x'),
        }),
    );
    assert_eq(texts(tree()), ['Wi-Fi', 'home', 'Connected', 'x']);
    const p = find(tree(), 'chip');
    assert_eq(
        [
            has(tree(), 'header'),
            p && has(p, 'Connected'),
            has(/** @type {Tree} */ (find(tree(), 'icon')), 'icon'),
        ],
        [true, false, true],
        "the pill's text is no class",
    );
    pill.set(3);
    await settle();
    assert_eq(find(tree(), 'chip')?.classes.includes('3'), false);
    pill.set('');
    await settle();
    assert_eq(texts(tree()), ['Wi-Fi', 'home', 'x'], 'an empty pill hides');
});

test('header: a reactive icon hides its box while null, and a plain null shows none', async () => {
    const icon = state(/** @type {string | null} */ ('bell'));
    const tree = mount(w.header('Title', { icon }));
    const box = () => find(tree(), 'icon');
    assert_eq(box()?.visible, true, 'shown with an icon');
    icon.set(null);
    await settle();
    assert_eq(box()?.visible, false, 'hidden while null');
    icon.set('bell');
    await settle();
    assert_eq(box()?.visible, true, 'shown again');
    const plain = mount(w.header('Title', { icon: null }));
    assert_eq(find(plain(), 'icon')?.visible ?? false, false, 'a plain null leaves no empty box');
});

test('header: a widget pill is used as it is', async () => {
    const tree = mount(
        w.header('Wi-Fi', { subtitle: 'home', pill: w.chip('Up', { tone: 'success' }) }),
    );
    assert_eq(texts(tree()), ['Wi-Fi', 'home', 'Up']);
    const p = find(tree(), 'chip');
    assert_eq([p && has(p, 'tone-success'), has(tree(), 'header')], [true, true]);
});

test('facts: a key and value per entry in aligned columns; a missing value hides the row', async () => {
    const value = state(/** @type {string | null} */ ('40 °C'));
    const tree = mount(w.section('Sensors', [w.facts([['CPU', value]])]));
    assert_eq(texts(tree()), ['Sensors', 'CPU', '40 °C']);
    assert_eq([has(tree(), 'section'), find(tree(), 'facts') !== undefined], [true, true]);
    const key = () => /** @type {Tree} */ (find(tree(), 'key'));
    assert_eq(key().text, 'CPU');
    value.set(null);
    await settle();
    assert_eq(
        [texts(tree()), tree().visible],
        [[], false],
        'the row hides with its value, and the section with its only row',
    );
});

test("facts: a function value is called and re-run, as a prop's would be", async () => {
    const v = state('up');
    const tree = mount(w.facts([['Link', () => v.get()]]));
    assert_eq(texts(tree()), ['Link', 'up']);
    v.set('down');
    await settle();
    assert_eq(texts(tree()), ['Link', 'down']);
});

test("table: rows of cells in aligned columns, its key column's text cells marked", async () => {
    const rows = state([
        ['Gateway', '192.168.1.1'],
        ['DNS', '9.9.9.9'],
    ]);
    const tree = mount(w.table(rows, { keys: true, key: (/** @type {unknown[]} */ [k]) => k }));
    assert_eq(cells(tree()), ['Gateway', '192.168.1.1', 'DNS', '9.9.9.9']);
    assert_eq(has(/** @type {Tree} */ (find(tree(), 'key')), 'key'), true);
    rows.set([['MAC', 'aa:bb']]);
    await settle();
    assert_eq(cells(tree()), ['MAC', 'aa:bb'], 'rows follow the list under their key');
});

test('table: keys is read once, so a reactive one is refused', () => {
    // @ts-expect-error on purpose: a function is not a boolean
    assert_eq(thrown(() => w.table([], { keys: () => true })).message.startsWith('w.table'), true);
});

test('table: a widget or icon cell is the widget, not its text', async () => {
    const tree = mount(w.table([[w.icon('bell'), 'x']]));
    const types = JSON.stringify(tree());
    assert_eq(types.includes('GtkImage'), true, 'the icon cell is an image');
    assert_eq(types.includes('GtkLabel'), true, 'the text cell is a label');
});

test('stat: caption and figure, a detail and note, a level bar and a chart only when given', () => {
    const plain = mount(w.stat('Memory', '3 GiB'));
    assert_eq([texts(plain()), has(plain(), 'stat')], [['Memory', '3 GiB'], true]);
    const full = mount(
        w.stat('Memory', '3 GiB', { detail: 'of 8', note: 'now', progress: 40, chart: [1, 2] }),
    );
    const types = JSON.stringify(full());
    assert_eq(
        [types.includes('GtkLevelBar'), types.includes('"graph"') || types.includes('Graph')],
        [true, true],
    );
    assert_eq(JSON.stringify(plain()).includes('GtkLevelBar'), false);
    assert_eq(has(plain(), 'compact'), false);
    assert_eq(has(mount(w.stat('CPU', '5%', { compact: true }))(), 'compact'), true);
});

test('item: spinner and insensitive while busy, its error reason under it', async () => {
    const join = action(function* () {
        yield new Promise(() => {});
    });
    const error = state(/** @type {Error | string | null} */ (null));
    const tree = mount(
        w.item({ title: 'home', subtitle: 'saved', busy: join.running, error, on_click: join }),
    );
    const button = () => tree().children[0];
    assert_eq([has(tree(), 'item'), has(tree(), 'busy'), button().sensitive], [true, false, true]);
    join();
    await settle();
    assert_eq([has(tree(), 'busy'), button().sensitive], [true, false]);
    error.set(Object.assign(new Error('network: join: x'), { reason: 'needs a password' }));
    await settle();
    const line = find(tree(), 'error');
    assert_eq(line && texts(line), ['needs a password']);
    error.set('plain');
    await settle();
    assert_eq(texts(/** @type {Tree} */ (find(tree(), 'error'))), ['plain']);
});

test('item: a given sensitive wins over busy', () => {
    const tree = mount(w.item({ title: 'a', busy: true, sensitive: true }));
    assert_eq(tree().children[0].sensitive, true);
});

test('item: the title and subtitle are cut with "…" rather than widening the row', () => {
    const tree = mount(w.item({ title: 'a', subtitle: 'b' }));
    const cut = ['title', 'subtitle'].map((c) => find(tree(), c)?.ellipsized);
    assert_eq(cut, [true, true]);
});

test('item: a box without on_click, a button with it; freed with its owner', () => {
    const widgets = live('widgets');
    const owner = new Owner(current_owner());
    const plain = mount(w.item({ title: 'a' }), owner);
    const clickable = mount(w.item({ title: 'a', on_click: () => {} }), owner);
    const line = (/** @type {() => Tree} */ t) => /** @type {Tree} */ (find(t(), 'line'));
    assert_eq([line(plain).type, line(clickable).type], ['GtkBox', 'GtkButton']);
    owner.dispose();
    assert_eq(live('widgets') <= widgets, true, 'its widgets are freed');
});

test('item: an unchecked check mark is laid out, hidden by class, so rows align', async () => {
    const checked = state(false);
    const tree = mount(w.item({ title: 'a', mark: 'check', checked }));
    const mark = () => /** @type {Tree} */ (find(tree(), 'mark'));
    assert_eq([mark().visible, has(mark(), 'unchecked')], [true, true]);
    checked.set(true);
    await settle();
    assert_eq([mark().visible, has(mark(), 'unchecked')], [true, false]);
});

test('item: its tone is on its root', () => {
    const tree = mount(w.item({ title: 'a', tone: 'danger' }));
    assert_eq([has(tree(), 'tone-danger'), has(tree(), 'toned')], [true, true]);
});

test('item: past max_chars the row is cut and its tooltip is the full text', async () => {
    const title = state('a long network name');
    const tree = mount(w.item({ title, subtitle: 'saved', max_chars: 10 }));
    const line = () => /** @type {Tree} */ (find(tree(), 'line'));
    assert_eq(find(tree(), 'title')?.ellipsized, true);
    assert_eq(line().tooltip, 'a long network name\nsaved');
    title.set('short');
    await settle();
    assert_eq(line().tooltip, null, 'no tooltip while it fits');
});

test('item: error null hides the error line, text shows it', async () => {
    assert_eq(find(mount(w.item({ title: 'a', error: null }))(), 'error'), undefined);
    const error = state(/** @type {string | null} */ (null));
    const tree = mount(w.item({ title: 'a', error }));
    assert_eq(find(tree(), 'error')?.visible, false);
    error.set('failed');
    await settle();
    assert_eq(find(tree(), 'error')?.visible, true);
});

test('item: confirm arms before on_click runs', async () => {
    let clicks = 0;
    const tree = mount(w.item({ title: 'Forget', confirm: true, on_click: () => clicks++ }));
    const line = () => /** @type {Tree} */ (find(tree(), 'line'));
    click(line());
    await settle();
    assert_eq([has(line(), 'armed'), clicks], [true, 0]);
    click(line());
    await settle();
    assert_eq([has(line(), 'armed'), clicks], [false, 1]);
});

test('item: trailing widgets sit in their slot; a widget may lead', () => {
    const tree = mount(
        w.item({ title: 'a', lead: w.label('L'), trailing: [w.label('1'), w.label('2')] }),
    );
    const trailing = find(tree(), 'trailing');
    const lead = find(tree(), 'lead');
    assert_eq([trailing && texts(trailing), lead && texts(lead)], [['1', '2'], ['L']]);
});

test('item: confirm needs on_click; one lead at most', () => {
    const fails = (/** @type {() => unknown} */ f) => {
        try {
            f();
            return false;
        } catch {
            return true;
        }
    };
    assert_eq(
        fails(() => w.item({ title: 'a', confirm: true })),
        true,
    );
    assert_eq(
        fails(() => w.item({ icon: 'bell', lead: w.label('L') })),
        true,
    );
    assert_eq(
        fails(() => w.item({ title: 'a', confirm: true, on_click: undefined })),
        true,
    );
    assert_eq(
        fails(() => w.item({ mark: () => 'check' })),
        true,
        'mark is fixed',
    );
    assert_eq(
        fails(() => w.item({ lead: state('x') })),
        true,
        'lead is a widget',
    );
});

test('level: the slider writes the value, the button toggles muted', async () => {
    const volume = state(/** @type {number | null} */ (40));
    const muted = state(false);
    const tree = mount(w.level(volume, { name: 'Speakers', muted, max: 200 }));
    assert_eq(
        texts(tree()),
        ['Speakers', '40%'],
        'the value is the percent; max bounds the slider',
    );
    const mute = () => /** @type {Tree} */ (find(tree(), 'mute'));
    assert_eq([mute().type, mute().tooltip], ['GtkButton', 'Mute']);
    click(mute());
    await settle();
    assert_eq([muted.peek(), has(tree(), 'muted'), mute().tooltip], [true, true, 'Unmute']);
    volume.set(100);
    await settle();
    assert_eq(texts(tree()).at(-1), '100%');
});

test('level: without a writable muted the icon is a plain badge, no button', () => {
    const tree = mount(w.level(state(40), { icon: 'bell', name: 'Screen' }));
    const mute = /** @type {Tree} */ (find(tree(), 'mute'));
    assert_eq([mute.type, JSON.stringify(tree()).includes('GtkButton')], ['GtkImage', false]);
});

test('choices: a button per option, .selected on the current; a click sets it', async () => {
    const profile = state('balanced');
    const tree = mount(
        w.choices(profile, ['power-saver', 'balanced'], { names: { 'power-saver': 'Saver' } }),
    );
    assert_eq(texts(tree()), ['Saver', 'balanced']);
    const [saver, balanced] = tree().children;
    assert_eq(
        [has(saver, 'choice'), has(saver, 'power-saver'), has(balanced, 'selected')],
        [true, true, true],
    );
    click(saver);
    await settle();
    assert_eq([profile.peek(), has(tree().children[0], 'selected')], ['power-saver', true]);
});

test('list: the placeholder shows once the status has a value and there are no rows', async () => {
    const items = state(/** @type {string[]} */ ([]));
    const loading = derive(function* () {
        const now = items.get();
        yield Promise.resolve();
        return now;
    });
    const tree = mount(
        w.list(items, (/** @type {string} */ s) => w.label(s), {
            empty: 'Nothing',
            empty_icon: 'bell',
            status: loading,
        }),
    );
    await settle();
    assert_eq([has(tree(), 'list'), texts(tree())], [true, ['Nothing']]);
    const empty = () => /** @type {Tree} */ (find(tree(), 'empty'));
    assert_eq(empty().visible, true);
    items.set(['a', 'b']);
    await settle();
    assert_eq(texts(tree()), ['a', 'b']);
    assert_eq(empty().visible, false, 'the whole placeholder hides once there are rows');
});

test('a grid row may return an array of cells, which follow the item under its key', async () => {
    const tctl = state(/** @type {string | null} */ ('40'));
    const facts = derive(() =>
        [
            ['TCTL', tctl.get()],
            ['VCORE', '1.2'],
        ].filter(([, v]) => v),
    );
    const tree = mount(
        w.column([
            w.grid(
                w.each(
                    facts,
                    (/** @type {any[]} cell signals */ [caption, value]) => [caption, value],
                    {
                        key: (/** @type {string[]} */ [caption]) => caption,
                    },
                ),
                { columns: 2 },
            ),
        ]),
    );
    assert_eq(cells(tree()), ['TCTL', '40', 'VCORE', '1.2']);
    tctl.set('41');
    await settle();
    assert_eq(cells(tree()), ['TCTL', '41', 'VCORE', '1.2']);
    tctl.set(null);
    await settle();
    assert_eq(cells(tree()), ['VCORE', '1.2']);
    const rows = tree().children.map((c) => c.cell?.row);
    assert_eq(rows, [0, 0], 'the cells left move up: none freed under the layout');
});

test('a grid row may hold a nested w.each: a week and its days', () => {
    const weeks = [{ id: 1, days: [1, 2, 3] }];
    const row = (/** @type {any} fields of a week */ week) => [
        w.label(String(week.id.get())),
        w.each(week.days, (/** @type {any} a day's signal */ d) => w.label(() => String(d.get()))),
    ];
    const tree = mount(w.column([w.grid(w.each(weeks, row), { columns: 4 })]));
    assert_eq(cells(tree()), ['1', '1', '2', '3']);
});

test('chip: text and icon, a tone and variant as classes; clickable with on_click', async () => {
    const tree = mount(w.chip('12', { icon: 'mail-unread-symbolic', tone: 'info' }));
    assert_eq(
        [texts(tree()), has(tree(), 'chip'), has(tree(), 'tone-info'), has(tree(), 'toned')],
        [['12'], true, true, true],
    );
    let clicked = false;
    const button = mount(w.chip('x', { on_click: () => (clicked = true) }));
    click(button());
    await settle();
    assert_eq([clicked, has(button(), 'chip')], [true, true]);
});

test('chip: hidden entirely while its text is empty', async () => {
    const tree = mount(w.chip(''));
    assert_eq(tree().visible, false, 'an empty pill takes no room');
    const text = state('x');
    const live = mount(w.chip(text));
    text.set('');
    await settle();
    assert_eq(live().visible, false);
});

test('module: a row on the module surface, the bar widget unit', async () => {
    const tree = mount(w.module([w.icon('bell'), 'Alarm']));
    assert_eq([texts(tree()), has(tree(), 'module')], [['Alarm'], true]);
    const named = mount(w.module(['x'], { name: 'widget', tooltip: 't' }));
    assert_eq([has(named(), 'module'), has(named(), 'widget')], [true, true]);
});

test("a component's hiding combines with a given visible, it isn't replaced", async () => {
    const text = state('x');
    const chip = mount(w.chip(text, { visible: true }));
    const banner = mount(w.banner(text, { visible: true }));
    text.set('');
    await settle();
    assert_eq(chip().visible, false, 'visible: true does not keep an empty chip');
    assert_eq(banner().visible, false, 'nor an empty banner');
    text.set('y');
    await settle();
    assert_eq([chip().visible, banner().visible], [true, true], 'both hold once there is text');
});

test('empty: icon over title and note, a spinner while loading', async () => {
    const loading = state(false);
    const tree = mount(w.empty('bell-symbolic', 'No notifications', { note: 'Quiet', loading }));
    assert_eq(texts(tree()), ['No notifications', 'Quiet']);
    assert_eq(
        [has(tree(), 'empty'), has(/** @type {Tree} */ (find(tree(), 'icon')), 'icon')],
        [true, true],
    );
    loading.set(true);
    await settle();
    assert_eq(texts(tree()), ['No notifications', 'Quiet'], 'the spinner replaces the icon');
    loading.set(false);
    await settle();
    assert_eq(tree().visible, true);
});

test('empty: an action goes under the note', () => {
    const tree = mount(
        w.empty('bell-symbolic', 'Offline', { action: w.button('Retry', { on_click: () => {} }) }),
    );
    assert_eq(texts(tree()), ['Offline', 'Retry']);
    assert_eq(find(tree(), 'action') !== undefined, true);
});

test('facts: values take the width left and wrap when asked', () => {
    const tree = mount(w.facts([['IP', '10.0.0.1']], { wrap: true }));
    const value = /** @type {Tree} */ (find(tree(), 'value'));
    assert_eq(
        [
            host.get(/** @type {number} */ (value.id), 'hexpand'),
            host.get(/** @type {number} */ (value.id), 'wrap'),
        ],
        [true, true],
    );
});

test('banner: a toned message on the status line; hides while the text does', async () => {
    const tree = mount(w.banner('Cooling stopped', { tone: 'warning' }));
    assert_eq(
        [
            texts(tree()),
            has(tree(), 'banner'),
            has(tree(), 'status_line'),
            has(tree(), 'tone-warning'),
        ],
        [['Cooling stopped'], true, true, true],
    );
    const text = state('Fine');
    const hideable = mount(w.banner(text, { tone: 'success' }));
    text.set('');
    await settle();
    assert_eq(hideable().visible, false);
});

test('gauge: a caption over the bar and its value, or a range bound on each side', async () => {
    const level = state(/** @type {number | null} */ (62));
    const tree = mount(w.gauge(level, { caption: 'Battery' }));
    assert_eq(texts(tree()), ['Battery', '62%']);
    const types = JSON.stringify(tree());
    assert_eq(types.includes('GtkLevelBar'), true, 'the value is a level bar');
    level.set(null);
    await settle();
    assert_eq(texts(tree()), ['Battery'], 'the value hides while unknown');
    const range = mount(w.gauge(50, { low: 'L', high: 'H', min: 10, max: 90 }));
    assert_eq(texts(range()), ['L', 'H']);
});

test('gauge: the bounds may be signals', async () => {
    const max = state(100);
    const tree = mount(w.gauge(62, { caption: 'Battery', max }));
    assert_eq(texts(tree()), ['Battery', '62%']);
    max.set(200);
    await settle();
    assert_eq(texts(tree()), ['Battery', '31%']);
});

test('ranked: the name, the figure as a share of max, and its bar', async () => {
    const tree = mount(w.ranked('firefox', 30, { max: 60 }));
    assert_eq([texts(tree()), has(tree(), 'ranked')], [['firefox', '50%'], true]);
    assert_eq(
        [
            has(/** @type {Tree} */ (find(tree(), 'name')), 'name'),
            find(tree(), 'figure') !== undefined,
        ],
        [true, true],
    );
});

test('ranked, gauge: a format function formats the figure, not read as a getter', async () => {
    /** @type {unknown[]} */
    const calls = [];
    const format = (/** @type {unknown} */ n) => {
        calls.push(n);
        return `${n} MiB`;
    };
    const ranked = mount(w.ranked('firefox', 512, { format }));
    const gauge = mount(w.gauge(62, { caption: 'Memory', format }));
    assert_eq(
        [texts(ranked()), texts(gauge()), calls],
        [
            ['firefox', '512 MiB'],
            ['Memory', '62 MiB'],
            [512, 62],
        ],
    );
});

test('message: icon, title with its time, body, source, actions and dismiss; urgency as tone', async () => {
    let dismissed = 0;
    let replied = '';
    const tree = mount(
        w.message({
            icon: 'bell',
            title: 'Summary',
            body: 'body text',
            time: '5 min ago',
            source: 'Mail',
            tone: 'danger',
            actions: [{ key: 'reply', label: 'Reply', run: () => (replied = 'x') }],
            dismiss: () => dismissed++,
            on_click: () => {},
        }),
    );
    assert_eq(texts(tree()), ['Summary', '5 min ago', 'body text', 'Mail', 'Reply']);
    assert_eq(
        [has(tree(), 'message'), has(tree(), 'tone-danger'), has(tree(), 'toned')],
        [true, true, true],
    );
    click(/** @type {Tree} */ (find(tree(), 'dismiss')));
    click(/** @type {Tree} */ (find(tree(), 'action')));
    await settle();
    assert_eq([dismissed, replied], [1, 'x']);
});

test('message: no actions, no dismiss, no click renders the card alone', async () => {
    const tree = mount(w.message({ title: 'Summary', body: 'text' }));
    assert_eq(texts(tree()), ['Summary', 'text']);
    assert_eq(find(tree(), 'actions'), undefined, 'no empty action row');
    assert_eq(find(tree(), 'dismiss'), undefined, 'no dismiss button');
    assert_eq(find(tree(), 'open')?.type, 'GtkBox', 'no button without on_click');
    const clickable = mount(w.message({ title: 'Summary', on_click: () => {} }));
    assert_eq(find(clickable(), 'open')?.type, 'GtkButton');
});

test('message: an action keeps its button under its key as the list changes', async () => {
    const actions = state([
        { key: 'reply', label: 'Reply', run: () => {} },
        { key: 'open', label: 'Open', run: () => {} },
    ]);
    const tree = mount(w.message({ title: 'S', actions }));
    const labels = () => all(tree(), 'action').map((b) => texts(b).join(''));
    assert_eq(labels(), ['Reply', 'Open']);
    const [reply_before] = all(tree(), 'action').map((b) => b.id);
    actions.set([
        { key: 'open', label: 'Open', run: () => {} },
        { key: 'reply', label: 'Reply', run: () => {} },
    ]);
    await settle();
    const rows = all(tree(), 'action');
    assert_eq(labels(), ['Open', 'Reply']);
    assert_eq(
        rows.find((b) => b.id === reply_before) !== undefined,
        true,
        'the button follows its key, not its position',
    );
});

/**
 * A container of `w.each` rows whose visibility each follows its own state; checks the container
 * still follows its rows after an update keeps some, and that it all frees with its owner.
 *
 * @param {(rows: any) => any} container
 */
async function follows_kept_rows(container) {
    const widgets = live('widgets');
    const handlers = live('handlers');
    const owner = new Owner(current_owner());
    const shown = { a: state(true), b: state(true), c: state(true) };
    const names = state(['a', 'b']);
    const row = (/** @type {'a' | 'b' | 'c'} */ n) => w.label(n, { visible: shown[n] });
    const tree = mount(container(w.each(names, row)), owner);
    const two_rows = live('handlers');
    names.set(['a', 'b', 'c']);
    await settle();
    names.set(['b', 'a']);
    await settle();
    assert_eq(live('handlers') <= two_rows, true, "a dropped row's handlers are freed at once");
    shown.a.set(false);
    shown.b.set(false);
    await settle();
    assert_eq(tree().visible, false, 'hides once every kept row is hidden');
    shown.a.set(true);
    await settle();
    assert_eq(tree().visible, true, 'shows again with a kept row');
    owner.dispose();
    assert_eq(
        [live('widgets') <= widgets, live('handlers') <= handlers],
        [true, true],
        'its widgets and handlers are freed',
    );
}

test('w.group follows rows a w.each update keeps', () =>
    // In a column, so the tree's first child is the group, not its first row.
    follows_kept_rows((rows) => w.column([w.group([rows])])));

test('w.section follows rows a w.each update keeps', () =>
    follows_kept_rows((rows) => w.section('Rows', [rows])));

test('w.section is a .card, or with flat the caption and rows alone', () => {
    const card = mount(w.section('Rows', ['a']));
    const flat = mount(w.section('Rows', ['a'], { flat: true }));
    assert_eq([has(card(), 'card'), has(card(), 'flat')], [true, false]);
    assert_eq([has(flat(), 'flat'), has(flat(), 'card')], [true, false]);
    assert_eq(texts(flat()), ['Rows', 'a']);
});

test('w.panel: header, status, the body in its own scrolled window, then the footer', () => {
    const tree = mount(
        w.panel({
            title: 'Wi-Fi',
            subtitle: 'On',
            actions: [w.button('r', { class: 'rescan', on_click: () => {} })],
            status: action(() => {}),
            width: 'sm',
            body: ['a', 'b'],
            footer: w.label('settings'),
        }),
    );
    const root = tree();
    assert_eq(
        ['panel', 'width-sm'].map((c) => has(root, c)),
        [true, true],
    );
    const parts = root.children.map((c) =>
        ['header', 'status_line', 'panel_scroll', 'panel_footer'].find((k) => has(c, k)),
    );
    assert_eq(parts, ['header', 'status_line', 'panel_scroll', 'panel_footer']);
    const scroll = /** @type {Tree} */ (find(root, 'panel_scroll'));
    assert_eq(scroll.type, 'GtkScrolledWindow');
    assert_eq([find(scroll, 'header'), find(scroll, 'panel_footer')], [undefined, undefined]);
    assert_eq(find(root, 'rescan') !== undefined, true, 'the actions trail the header');
    assert_eq(texts(scroll), ['a', 'b']);
});

test('w.panel shows its empty state while no body item is visible, live', async () => {
    const names = state(['a']);
    const shown = state(true);
    const tree = mount(
        w.panel({
            title: 'Devices',
            body: [
                w.each(names, (/** @type {string} */ n) => w.label(n)),
                w.section('More', [w.label('m', { visible: shown })]),
            ],
            empty: { icon: 'bell', title: 'No devices', note: 'Pair one' },
        }),
    );
    const showing = () => {
        const t = tree();
        return [find(t, 'panel_scroll')?.visible, find(t, 'empty')?.visible];
    };
    assert_eq(showing(), [true, false]);
    names.set([]);
    shown.set(false);
    await settle();
    assert_eq(showing(), [false, true], 'every item hidden: the empty state');
    assert_eq(texts(tree()).includes('No devices'), true);
    shown.set(true);
    await settle();
    assert_eq(showing(), [true, false], 'one item back: the body');
});

test("a bad w.panel 'empty' field throws at the call", () => {
    let message = '';
    try {
        // @ts-expect-error: a bad title, on purpose
        w.panel({ empty: { title: {} } });
    } catch (e) {
        message = String(e);
    }
    assert_eq(message.includes("w.panel: 'empty'"), true, message);
});

test('the parts free with their owner', () => {
    const parts = [
        w.header('Title', { icon: 'bell', pill: 'on' }),
        w.section('Sensors', [w.facts([['CPU', '40']])]),
        w.stat('Memory', '3 GiB', { detail: 'of 8', progress: 40, chart: [1, 2] }),
        w.item({ icon: 'bell', title: 'a', subtitle: 'b' }),
        w.level(state(40), { icon: 'bell', name: 'Speakers', muted: state(false) }),
        w.choices(state('b'), ['a', 'b', 'c']),
        w.list(state([]), (/** @type {string} */ s) => w.label(s), { empty: 'None' }),
        w.chip('x'),
        w.empty('bell', 'Nothing'),
        w.banner('Loading…'),
        w.gauge(50, { caption: 'Battery' }),
        w.ranked('firefox', 30),
        w.table([['a', 'b']]),
        w.facts([['a', 'b']]),
        w.message({ title: 'Summary', body: 'text' }),
        w.section('Flat', ['a'], { flat: true }),
        w.panel({
            title: 'Panel',
            actions: [w.button('r', { on_click: () => {} })],
            status: action(() => {}),
            body: [w.each(state(['a']), (/** @type {string} */ s) => w.label(s))],
            empty: { icon: 'bell', title: 'None' },
            footer: 'f',
        }),
    ];
    for (const part of parts) {
        const widgets = live('widgets');
        const owner = new Owner(current_owner());
        mount(part, owner);
        owner.dispose();
        assert_eq(live('widgets') <= widgets, true, 'its widgets are freed');
    }
});

await run();
