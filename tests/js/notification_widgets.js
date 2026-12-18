// w.notifications (builtins.md) over a fake source: the count as a capped badge, DND, `.new` after
// a rise, actions and tooltip lines by what the daemon can do, hidden while unavailable; and the
// centre (`bar.dropdowns.notifications`): grouping, the body cut, dismiss, clear, actions.
// Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test, until, wait } from './harness.js';

needs_display();

const { dropdowns, icon, state, w } = await import('lunebar');
const bell = await import('lunebar:/lunebar/builtins/notifications.js');
const { format_tooltip } = await import('lunebar:/lunebar/widgets/tooltip.js');
const { assert_frees, has, on_bar, opened, texts, with_class } = await import('./tree.js');

const SWAYNC = { panel: true, dnd: true, history: false, dismiss: false, actions: false };
const MAKO = { panel: true, dnd: true, history: true, dismiss: true, actions: true };

/**
 * A stand-in for svc.notifications; `asked` records its methods' calls.
 *
 * @param {typeof SWAYNC} [can]
 * @param {import('lunebar:/lunebar/notifications.js').Entry[]} [entries]
 */
function fake(can = SWAYNC, entries = []) {
    const asked = /** @type {string[]} */ ([]);
    return {
        asked,
        available: state(true),
        daemon: state(/** @type {'swaync' | 'mako' | 'dunst' | null} */ ('swaync')),
        count: state(0),
        dnd: state(false),
        can: state(Object.freeze(can)),
        history: state(entries),
        toggle_panel: () => void asked.push('panel'),
        dismiss: (/** @type {number} */ id) => void asked.push(`dismiss ${id}`),
        clear: () => void asked.push('clear'),
        invoke: (/** @type {number} */ id, /** @type {string} */ key) =>
            void asked.push(`invoke ${id} ${key}`),
    };
}

/**
 * @param {number} id
 * @param {string} app
 * @param {Partial<import('lunebar:/lunebar/notifications.js').Entry>} [more]
 * @returns {import('lunebar:/lunebar/notifications.js').Entry}
 */
const entry = (id, app, more = {}) => ({
    id,
    app,
    app_icon: null,
    summary: `Summary ${id}`,
    body: '',
    time: Date.now() / 1000 - 300,
    urgency: 'normal',
    actions: [],
    live: false,
    ...more,
});

test('the count as a badge, capped at 99+; .unread and the daemon as classes', async () => {
    const source = fake();
    const widget = on_bar(w.notifications({ name: 'count', source }));
    assert_eq([widget().visible, texts(widget())], [true, []], 'no badge at 0');
    assert_eq([has(widget(), 'unread'), has(widget(), 'swaync')], [false, true]);
    source.count.set(3);
    await settle();
    assert_eq([texts(widget()), has(widget(), 'unread')], [['3'], true]);
    source.count.set(120);
    await settle();
    assert_eq(texts(widget()), ['99+']);
    const plain = on_bar(w.notifications({ name: 'plain', source, badge: false }));
    assert_eq([texts(plain()), has(plain(), 'unread')], [[], true], 'badge: false');
});

test('.dnd in do not disturb; hidden while unavailable', async () => {
    const source = fake();
    const widget = on_bar(w.notifications({ name: 'dnd', source }));
    source.dnd.set(true);
    await settle();
    assert_eq(has(widget(), 'dnd'), true);
    source.available.set(false);
    await settle();
    assert_eq(widget().visible, false);
});

test('.new for 400 ms after the count rises, not when it falls', async () => {
    const source = fake();
    source.count.set(2);
    const widget = on_bar(w.notifications({ name: 'rising', source }));
    await wait(50);
    assert_eq(has(widget(), 'new'), false, 'not for the first count');
    source.count.set(3);
    await until(() => has(widget(), 'new'));
    await until(() => !has(widget(), 'new'), 1000);
    source.count.set(1);
    await wait(50);
    assert_eq(has(widget(), 'new'), false);
});

test("clicks act only where the daemon can; tooltips say what's there", () => {
    const source = fake();
    source.count.set(3);
    bell.open_panel(source);
    bell.toggle_dnd(source);
    assert_eq([source.asked, source.dnd.peek()], [['panel'], true]);
    source.dnd.set(false);
    assert_eq(
        format_tooltip(bell.tooltip(source)),
        '3 notifications\nClick to open the notifications · right-click to turn do not disturb on',
    );
    source.dnd.set(true);
    assert_eq(
        format_tooltip(bell.tooltip(source)),
        'Do not disturb · 3 unread\nClick to open the notifications · right-click to turn do not disturb off',
    );
    source.dnd.set(false);
    const history_only = fake({ ...MAKO, panel: false, dnd: false });
    assert_eq(
        format_tooltip(bell.tooltip(history_only)),
        '0 notifications\nClick to open the notifications',
        'mako without a panel opens the centre',
    );
    const own = fake(MAKO);
    const opens = /** @type {string[]} */ ([]);
    bell.open_panel(own, { dropdown: { open: () => void opens.push('centre') } });
    assert_eq([opens, own.asked], [['centre'], []], 'a daemon without a panel: the centre');
    const limited = fake({ ...SWAYNC, panel: false, dnd: false });
    bell.open_panel(limited);
    bell.toggle_dnd(limited);
    assert_eq([limited.asked, limited.dnd.peek()], [[], false], 'no abilities, no actions');
    limited.dnd.set(true);
    assert_eq(format_tooltip(bell.tooltip(limited)), 'Do not disturb');
});

test('the centre: grouped by app, newest first; empty state', async () => {
    const source = fake(MAKO, [
        entry(4, 'Mail', { body: 'x '.repeat(200) }),
        entry(3, 'Chat', { app_icon: 'file:///icons/chat.png' }),
        entry(2, 'Mail', { urgency: 'critical' }),
    ]);
    const open = opened(() => dropdowns.notifications({ source }));
    await settle();
    const rows = () => with_class(open.tree(), 'message');
    assert_eq(
        with_class(open.tree(), 'message')
            .flatMap((m) => with_class(m, 'icon'))
            .map((t) => t.type),
        ['GtkImage', 'GtkImage', 'GtkImage'],
        'a file icon is an icon, at icon size, not a picture at its own',
    );
    assert_eq(
        texts(open.tree()).filter((t) => /^(Mail|Chat|Summary)/.test(t)),
        ['Mail', 'Summary 4', 'Summary 2', 'Summary 3', 'Chat'],
        'Mail has two, under its name; Chat one, its name on the row',
    );
    assert_eq([has(rows()[1], 'tone-danger'), has(rows()[0], 'grouped')], [true, true]);
    const body = texts(rows()[0]).find((t) => t.startsWith('x x'));
    assert_eq(body?.length, 140, 'the body is cut to about two lines');
    assert_eq(texts(rows()[0]).includes('5 min ago'), true);
    source.history.set([entry(4, 'Mail', { time: null })]);
    await settle();
    assert_eq(texts(rows()[0]), ['Summary 4', 'Mail'], 'no time when unknown');
    source.history.set([]);
    await settle();
    assert_eq(texts(open.tree()).includes('No notifications'), true);
    open.dispose();
});

test('the centre: dismiss, clear all, and actions only on shown rows', async () => {
    const actions = [
        { key: 'default', label: 'Open' },
        { key: 'reply', label: 'Reply' },
    ];
    const source = fake(MAKO, [
        entry(2, 'Mail', { live: true, actions }),
        entry(1, 'Chat', { actions }),
    ]);
    const open = opened(() => dropdowns.notifications({ source }));
    await settle();
    const [shown, past] = with_class(open.tree(), 'message');
    /** @param {{ id: number | null }} t */
    const click = (t) => host.emit(/** @type {number} a widget JS made */ (t.id), 'clicked', null);
    const reply_of = (/** @type {import('./tree.js').Tree} */ t) =>
        with_class(t, 'actions')[0].children[0];
    assert_eq(
        [texts(shown).includes('Reply'), texts(past).includes('Reply')],
        [true, true],
        'every card keeps its buttons',
    );
    assert_eq([reply_of(shown).sensitive, reply_of(past).sensitive], [true, false]);
    click(with_class(shown, 'open')[0]);
    click(with_class(past, 'open')[0]);
    const reply = with_class(shown, 'actions')[0].children[0];
    click(reply);
    click(with_class(past, 'dismiss')[0]);
    const clear = () => with_class(open.tree(), 'clear')[0];
    click(clear());
    await settle();
    assert_eq(source.asked, ['invoke 2 default', 'invoke 2 reply', 'dismiss 1'], 'armed');
    assert_eq([has(clear(), 'armed'), clear().tooltip], [true, 'Click again to clear']);
    click(clear());
    await settle();
    assert_eq(source.asked.at(-1), 'clear');
    open.dispose();
});

test('the bell, crossed in DND; freeing frees it', async () => {
    assert_eq([icon.bell !== undefined, icon.bell_off !== undefined], [true, true]);
    const source = fake();
    await assert_frees(() => w.notifications({ source }));
    // The default source lingers after its first reader, so it is warmed to count steady.
    opened(() => w.notifications()).dispose();
    await settle();
    await assert_frees(() => w.notifications());
    await assert_frees(() => dropdowns.notifications({ source: fake(MAKO, [entry(1, 'Mail')]) }));
});

await run();
