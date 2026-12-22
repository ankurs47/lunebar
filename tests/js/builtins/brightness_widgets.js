// w.brightness and its dropdown (builtins.md) over fake displays: the bar's own display with its
// kind as a class, hidden without one, and the dropdown's level rows, holding `live`
// while it shows. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, settle, test } from '../harness.js';

needs_display();

const DISPLAYS = [
    {
        id: 'backlight:intel',
        name: 'Built-in display',
        kind: 'backlight',
        level: 40,
        output: 'eDP-1',
    },
    { id: 'ddc:6', name: 'DELL U2723QE', kind: 'ddc', level: 70, output: 'DP-1' },
];

host.fake_service('brightness', { displays: DISPLAYS });
const { w } = await import('lunebar');
const { brightness_list } = await import('lunebar:/builtins/brightness.js');
const { assert_frees, has, on_bar, opened, texts, with_class } = await import('../tree.js');
host.service_configure('brightness', { linger: 0 });

// First, while the feed is stopped: real backlights are read as the feed starts, and the render
// that starts it must not be where that snapshot is written.
test('a feed that publishes as it starts reaches the widget that started it', async () => {
    assert_eq(host.service_following('brightness').levels, false);
    host.fake_service(
        'brightness',
        { displays: [{ ...DISPLAYS[0], level: 55 }] },
        { on_follow: true },
    );
    const widget = on_bar(w.brightness({ name: 'started' }));
    await settle();
    assert_eq(texts(widget()), ['55%']);
    host.fake_service('brightness', { displays: DISPLAYS });
    await settle();
});

test("the bar's own display, its kind as a class; primary takes the first", async () => {
    await settle();
    // The test bars are on DP-1, the monitor's output.
    const own = on_bar(w.brightness({ name: 'a' }));
    assert_eq([texts(own()), has(own(), 'ddc'), has(own(), 'backlight')], [['70%'], true, false]);
    assert_eq(
        own().tooltip?.endsWith('· 70%\nClick to see every display · scroll to change it'),
        true,
    );
    const primary = on_bar(w.brightness({ display: 'primary', name: 'b' }));
    assert_eq([texts(primary()), has(primary(), 'backlight')], [['40%'], true]);
    assert_eq(texts(on_bar(w.brightness({ percent: false, name: 'c' }))()), []);
});

test('hidden without a display', async () => {
    host.fake_service('brightness', { displays: [] });
    await settle();
    const widget = on_bar(w.brightness({ name: 'd' }));
    assert_eq(widget().visible, false);
    host.fake_service('brightness', { displays: DISPLAYS });
    await settle();
    assert_eq(widget().visible, true);
});

test('the dropdown: a level row per display, holding live while open', async () => {
    host.fake_service('brightness', { displays: DISPLAYS });
    await settle();
    const open = opened(() => brightness_list());
    assert_eq(host.service_following('brightness').live, true);
    const displays = with_class(open.tree(), 'display');
    assert_eq(displays.map(texts), [
        ['Built-in display', '40%'],
        ['DELL U2723QE', '70%'],
    ]);
    assert_eq([has(displays[0], 'backlight'), has(displays[1], 'ddc')], [true, true]);
    open.dispose();
    await settle();
    assert_eq(host.service_following('brightness').live, false);
});

test('the dropdown frees what it made', async () => {
    await assert_frees(() => brightness_list());
});

await run();
