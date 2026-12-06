// w.battery, its dropdown and w.power_profile (builtins.md) over fake daemons: the states as
// classes, the text, hidden while their service can't fill them, and the dropdown's sections.
// Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test } from './harness.js';

needs_display();

const LAPTOP = { id: '/display', kind: 'battery', percent: 54, state: 'discharging', rate: 9.5 };
const MOUSE = { id: '/mouse', kind: 'mouse', name: 'MX', percent: 80, state: 'discharging' };
const PROFILES = ['power-saver', 'balanced', 'performance'];

/** @param {Record<string, unknown>} [display] @param {boolean} [on_battery] */
const battery = (display = {}, on_battery = true) =>
    host.fake_battery({ on_battery, display: { ...LAPTOP, ...display }, devices: [MOUSE] });

/** @param {Record<string, unknown>} [changes] */
const power = (changes = {}) =>
    host.fake_power({ logind: true, profile: 'balanced', profiles: PROFILES, ...changes });

battery();
power();
const { w } = await import('lunebar');
const { bar_specs, build_content } = await import('lunebar:/lunebar/bars.js');
const { battery_details } = await import('lunebar:/lunebar/builtins/battery.js');
const { build, Mount } = await import('lunebar:/lunebar/widgets/mount.js');
const { current_owner, Owner } = await import('lunebar:/lunebar/owner.js');

/** @typedef {{ type: string, classes: string[], visible: boolean, text: string | null, children: Tree[] }} Tree */

const output = { connector: 'DP-1', make: '', model: '', description: '' };

/** @param {import('lunebar:/lunebar/widgets/blueprint.js').Blueprint} widget */
function on_bar(widget) {
    const [spec] = bar_specs({ main: { center: [widget] } });
    const { widget: content } = build_content(spec, output);
    return () => /** @type {Tree} */ (host.inspect(content.id)).children[1].children[0];
}

/** @param {Tree} t @returns {string[]} */
const texts = (t) => (t.visible ? [...(t.text ? [t.text] : []), ...t.children.flatMap(texts)] : []);

/** @param {Tree} t @param {string} c */
const has = (t, c) => t.classes.includes(c);

/** @param {Tree} t @param {string} c @returns {Tree[]} */
const with_class = (t, c) => [
    ...(has(t, c) ? [t] : []),
    ...t.children.flatMap((x) => with_class(x, c)),
];

/** The laptop's entry. @param {Tree} t */
const laptop = (t) => with_class(t, 'laptop')[0];

test("the laptop's entry: its percent, and its states as classes", async () => {
    battery();
    await settle();
    const widget = on_bar(w.battery({ name: 'a', peripherals: false }));
    assert_eq([widget().visible, texts(widget())], [true, ['54%']]);
    assert_eq([has(laptop(widget()), 'warning'), has(laptop(widget()), 'plugged')], [false, false]);
    battery({ percent: 15 });
    await settle();
    assert_eq([has(laptop(widget()), 'warning'), has(laptop(widget()), 'critical')], [true, false]);
    battery({ percent: 8 });
    await settle();
    assert_eq([has(laptop(widget()), 'warning'), has(laptop(widget()), 'critical')], [false, true]);
    battery({ percent: 8, state: 'charging' }, false);
    await settle();
    const l = laptop(widget());
    assert_eq(
        [has(l, 'critical'), has(l, 'charging'), has(l, 'plugged')],
        [false, true, true],
        'low charge only matters on the battery',
    );
});

test('format replaces the percent; hidden with no battery at all', async () => {
    battery();
    await settle();
    const formatted = on_bar(
        w.battery({
            name: 'b',
            peripherals: false,
            format: (/** @type {{ rate: number }} */ c) => `${c.rate} W`,
        }),
    );
    assert_eq(texts(formatted()), ['9.5 W']);
    const widget = on_bar(w.battery({ name: 'c' }));
    host.fake_battery({ on_battery: false, display: null, devices: [] });
    await settle();
    assert_eq(widget().visible, false);
});

test('every peripheral after the laptop, each with its own states', async () => {
    const keyboard = { id: '/kbd', kind: 'keyboard', name: 'K', percent: 15, state: 'discharging' };
    host.fake_battery({ on_battery: true, display: LAPTOP, devices: [MOUSE, keyboard] });
    await settle();
    const widget = on_bar(w.battery({ name: 'd' }));
    assert_eq(texts(widget()), ['54%', '15%', '80%'], 'the laptop, then by kind');
    const [kbd, mouse] = with_class(widget(), 'peripheral');
    assert_eq(
        [has(kbd, 'warning'), has(mouse, 'warning'), has(mouse, 'plugged')],
        [true, false, false],
    );
    host.fake_battery({ on_battery: false, display: null, devices: [MOUSE, keyboard] });
    await settle();
    assert_eq([widget().visible, texts(widget())], [true, ['15%', '80%']], 'a desktop');
    const only_low = on_bar(w.battery({ name: 'e', peripherals: 'low' }));
    assert_eq(texts(only_low()), ['15%']);
    const laptop_only = on_bar(w.battery({ name: 'f', peripherals: false }));
    assert_eq(laptop_only().visible, false);
    host.fake_battery({ on_battery: false, display: null, devices: [{ ...MOUSE, state: 'full' }] });
    await settle();
    assert_eq(has(with_class(widget(), 'peripheral')[0], 'plugged'), false, 'a full mouse');
    assert_eq(only_low().visible, false);
});

test('the dropdown: the charge, the profile picker and the other devices', async () => {
    battery();
    power();
    await settle();
    const owner = new Owner(current_owner());
    const content = owner.run(() => battery_details());
    const widget = build(content, new Mount({ output, bar: 'main', owner }));
    const tree = () => /** @type {Tree} */ (host.inspect(widget.id));
    const all = texts(tree());
    assert_eq(all.slice(0, 3), ['54%', 'On battery', '9.5 W']);
    const segments = with_class(tree(), 'segment');
    assert_eq(segments.length, 3);
    assert_eq(
        segments.map((s) => has(s, 'active')),
        [false, true, false],
    );
    assert_eq(all.slice(-3), ['Devices', 'MX', '80%']);
    power({ profile: null, profiles: [] });
    await settle();
    assert_eq(with_class(tree(), 'profile')[0].visible, false);
    owner.dispose();
});

test('bar.dropdowns.power_profiles is the picker on its own', async () => {
    power({ profile: 'power-saver' });
    await settle();
    const { dropdowns } = await import('lunebar');
    const owner = new Owner(current_owner());
    const content = owner.run(() => dropdowns.power_profiles());
    const widget = build(content, new Mount({ output, bar: 'main', owner }));
    const tree = /** @type {Tree} */ (host.inspect(widget.id));
    assert_eq(texts(tree), ['Power saver', 'Balanced', 'Performance']);
    assert_eq(
        with_class(tree, 'segment').map((s) => has(s, 'active')),
        [true, false, false],
    );
    owner.dispose();
});

test('the power profile: its name and class; hidden without the daemon', async () => {
    power();
    await settle();
    const widget = on_bar(w.power_profile());
    assert_eq([texts(widget()), has(widget(), 'balanced')], [['Bal'], true]);
    power({ profile: 'performance', degraded: 'high-operating-temperature' });
    await settle();
    assert_eq([texts(widget()), has(widget(), 'performance')], [['Perf'], true]);
    assert_eq(has(widget(), 'degraded'), true);
    const named = on_bar(w.power_profile({ name: 'p', names: { performance: 'Fast' } }));
    assert_eq(texts(named()), ['Fast']);
    power({ profile: null, profiles: [] });
    await settle();
    assert_eq(widget().visible, false);
});

await run();
