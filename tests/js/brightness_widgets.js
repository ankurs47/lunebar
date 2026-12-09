// w.brightness and its dropdown (builtins.md) over fake displays: the bar's own display with its
// kind as a class, hidden without one, and the dropdown's sliders and presets, holding `live`
// while it shows. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test } from './harness.js';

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

host.fake_brightness({ displays: DISPLAYS });
const { w } = await import('lunebar');
const { brightness_list } = await import('lunebar:/lunebar/builtins/brightness.js');
const { assert_frees, has, on_bar, opened, texts, with_class } = await import('./tree.js');
host.service_configure('brightness', { linger: 0 });

test("the bar's own display, its kind as a class; primary takes the first", async () => {
    await settle();
    // The test bars are on DP-1, the monitor's output.
    const own = on_bar(w.brightness({ name: 'a' }));
    assert_eq([texts(own()), has(own(), 'ddc'), has(own(), 'backlight')], [['70%'], true, false]);
    const primary = on_bar(w.brightness({ display: 'primary', name: 'b' }));
    assert_eq([texts(primary()), has(primary(), 'backlight')], [['40%'], true]);
    assert_eq(texts(on_bar(w.brightness({ percent: false, name: 'c' }))()), []);
});

test('hidden without a display', async () => {
    host.fake_brightness({ displays: [] });
    await settle();
    const widget = on_bar(w.brightness({ name: 'd' }));
    assert_eq(widget().visible, false);
    host.fake_brightness({ displays: DISPLAYS });
    await settle();
    assert_eq(widget().visible, true);
});

test('the dropdown: a slider and presets per display, holding live while open', async () => {
    host.fake_brightness({ displays: DISPLAYS });
    await settle();
    const open = opened(() => brightness_list({ presets: [25, 70] }));
    assert_eq(host.brightness_following().live, true);
    const shown = texts(open.tree());
    for (const t of ['Brightness', 'Built-in display', 'DELL U2723QE', '25%', '70%']) {
        assert_eq(shown.includes(t), true, `'${t}' in ${JSON.stringify(shown)}`);
    }
    const displays = with_class(open.tree(), 'display');
    assert_eq([displays.length, has(displays[1], 'ddc')], [2, true]);
    const active = with_class(displays[1], 'active');
    assert_eq(texts(active[0]), ['70%'], 'the preset at the level is lit');
    open.dispose();
    await settle();
    assert_eq(host.brightness_following().live, false);
});

test('the dropdown frees what it made', async () => {
    await assert_frees(() => brightness_list());
});

await run();
