// w.notifications (builtins.md) over a fake source: the count as a capped badge, DND, `.new` after
// a rise, actions and tooltip lines by what the daemon can do, hidden while unavailable.
// Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { assert_eq, needs_display, run, settle, test, until, wait } from './harness.js';

needs_display();

const { icon, state, w } = await import('lunebar');
const bell = await import('lunebar:/lunebar/builtins/notifications.js');
const { assert_frees, has, on_bar, texts } = await import('./tree.js');

/** A stand-in for svc.notifications; `asked` records its methods' calls. */
function fake(can = { panel: true, dnd: true }) {
    const asked = /** @type {string[]} */ ([]);
    return {
        asked,
        available: state(true),
        daemon: state('swaync'),
        count: state(0),
        dnd: state(false),
        can: state(Object.freeze(can)),
        toggle_panel: () => asked.push('panel'),
    };
}

test('the count as a badge, capped at 99+; .unread and the daemon as classes', async () => {
    const source = fake();
    const widget = on_bar(w.notifications({ source }));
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
    const widget = on_bar(w.notifications({ source }));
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
    const widget = on_bar(w.notifications({ source }));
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
        bell.tooltip(source),
        '3 notifications · click to open the panel · right click to turn do not disturb on',
    );
    const limited = fake({ panel: false, dnd: false });
    bell.open_panel(limited);
    bell.toggle_dnd(limited);
    assert_eq([limited.asked, limited.dnd.peek()], [[], false], 'no abilities, no actions');
    limited.dnd.set(true);
    assert_eq(bell.tooltip(limited), 'Do not disturb');
});

test('the bell, crossed in DND; freeing frees it', async () => {
    assert_eq([icon.bell !== undefined, icon.bell_off !== undefined], [true, true]);
    const source = fake();
    await assert_frees(() => w.notifications({ source }));
    await assert_frees(() => w.notifications());
});

await run();
