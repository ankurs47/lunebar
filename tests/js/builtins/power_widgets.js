// w.battery, w.peripherals, w.power_profile and w.power_menu (builtins.md), and their dropdowns, over fake
// daemons: the states as classes, the text, hidden while their service can't fill them.
// Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, settle, test, thrown } from '../harness.js';

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */

needs_display();

const LAPTOP = { id: '/display', kind: 'battery', percent: 54, state: 'discharging', rate: 9.5 };
const MOUSE = { id: '/mouse', kind: 'mouse', name: 'MX', percent: 80, state: 'discharging' };
const KEYBOARD = { id: '/kbd', kind: 'keyboard', name: 'K', percent: 15, state: 'discharging' };
const PROFILES = ['power-saver', 'balanced', 'performance'];

/** @param {Record<string, unknown>} [display] @param {boolean} [on_battery] */
const battery = (display = {}, on_battery = true) =>
    host.fake_service('battery', {
        on_battery,
        display: { ...LAPTOP, ...display },
        devices: [MOUSE],
    });

/** @param {Record<string, unknown>[]} devices */
const desktop = (devices) =>
    host.fake_service('battery', { on_battery: false, display: null, devices });

/** @param {Record<string, unknown>} [changes] */
const power = (changes = {}) =>
    host.fake_service('power', {
        logind: true,
        profile: 'balanced',
        profiles: PROFILES,
        ...changes,
    });

battery();
power();
const { caps, dropdowns, state, w } = await import('lunebar');
const { assert_frees, has, on_bar, opened, texts, with_class } = await import('../tree.js');

test('the battery: its percent, and its meaning as a tone', async () => {
    battery();
    await settle();
    const widget = on_bar(w.battery({ name: 'a' }));
    assert_eq([widget().visible, texts(widget())], [true, ['54%']], 'the laptop only');
    assert_eq([has(widget(), 'tone-warning'), has(widget(), 'plugged')], [false, false]);
    battery({ percent: 15 });
    await settle();
    assert_eq([has(widget(), 'tone-warning'), has(widget(), 'tone-danger')], [true, false]);
    battery({ percent: 8 });
    await settle();
    assert_eq([has(widget(), 'tone-warning'), has(widget(), 'tone-danger')], [false, true]);
    battery({ percent: 8, state: 'charging' }, false);
    await settle();
    assert_eq(
        [has(widget(), 'tone-danger'), has(widget(), 'tone-success'), has(widget(), 'plugged')],
        [false, true, true],
        'low charge only matters on the battery',
    );
});

test('the battery: a source stands in for UPower; freeing frees it', async () => {
    const source = {
        available: state(true),
        percent: state(40),
        state: state('charging'),
        on_battery: state(false),
        time_to_empty: state(null),
        time_to_full: state(600),
        rate: state(null),
    };
    const widget = on_bar(w.battery({ name: 'b', source }));
    assert_eq([texts(widget()), has(widget(), 'tone-success')], [['40%'], true]);
    source.on_battery.set(true);
    await settle();
    assert_eq([has(widget(), 'tone-success'), has(widget(), 'plugged')], [false, false]);
    await assert_frees(() => w.battery({ source }));
    await assert_frees(() => w.battery());
});

test("a class given joins the battery's own", async () => {
    battery({ percent: 8 });
    await settle();
    const widget = on_bar(w.battery({ name: 'd', class: 'mine' }));
    assert_eq(
        ['mine', 'tone-danger', 'meter', 'battery'].map((c) => has(widget(), c)),
        [true, true, true, true],
    );
});

test('format replaces the percent; hidden without a laptop battery', async () => {
    battery();
    await settle();
    const formatted = on_bar(
        w.battery({ name: 'b', format: (/** @type {{ rate: number }} */ c) => `${c.rate} W` }),
    );
    assert_eq(texts(formatted()), ['9.5 W']);
    const widget = on_bar(w.battery({ name: 'c' }));
    desktop([MOUSE]);
    await settle();
    assert_eq(widget().visible, false, 'a mouse is w.peripherals');
});

test('peripherals: a source stands in for UPower; freeing frees it', async () => {
    const device = {
        id: '/pen',
        kind: state('tablet'),
        name: state('Pen'),
        percent: state(9),
        state: state('discharging'),
    };
    const source = { devices: state([device]) };
    const widget = on_bar(w.peripherals({ name: 'p', source }));
    assert_eq([widget().visible, has(widget(), 'tone-danger')], [true, true]);
    device.state.set('charging');
    await settle();
    assert_eq([has(widget(), 'tone-danger'), has(widget(), 'tone-success')], [false, true]);
    await assert_frees(() => w.peripherals({ source }));
    await assert_frees(() => w.peripherals());
});

test('peripherals: one icon, tinted while any device is low; hidden without any', async () => {
    desktop([MOUSE]);
    await settle();
    const widget = on_bar(w.peripherals());
    assert_eq([widget().visible, texts(widget())], [true, []], 'an icon, no number');
    assert_eq([has(widget(), 'tone-warning'), has(widget(), 'tone-danger')], [false, false]);
    desktop([MOUSE, KEYBOARD]);
    await settle();
    assert_eq([has(widget(), 'tone-warning'), has(widget(), 'tone-danger')], [true, false]);
    desktop([MOUSE, { ...KEYBOARD, percent: 5 }]);
    await settle();
    assert_eq([has(widget(), 'tone-warning'), has(widget(), 'tone-danger')], [false, true]);
    desktop([MOUSE, { ...KEYBOARD, percent: 5, state: 'charging' }]);
    await settle();
    assert_eq([has(widget(), 'tone-danger'), has(widget(), 'tone-success')], [false, true]);
    battery();
    await settle();
    assert_eq(widget().visible, true, 'beside a laptop battery too');
    host.fake_service('battery', { on_battery: true, display: LAPTOP, devices: [] });
    await settle();
    assert_eq(widget().visible, false);
});

test("peripherals' dropdown lists every device, the low ones tinted", async () => {
    desktop([MOUSE, KEYBOARD]);
    await settle();
    const list = opened(() => dropdowns.peripherals());
    assert_eq(texts(list.tree()), ['Devices', 'K', '15%', 'MX', '80%']);
    const rows = with_class(list.tree(), 'device');
    assert_eq(
        rows.map((r) => with_class(r, 'tone-warning').length > 0),
        [true, false],
    );
    list.dispose();
});

test('bar.dropdowns.power_profiles is the picker, for a panel', async () => {
    power({ profile: 'power-saver' });
    await settle();
    const picker = opened(() => dropdowns.power_profiles());
    assert_eq(texts(picker.tree()), ['Power saver', 'Balanced', 'Performance']);
    assert_eq(
        with_class(picker.tree(), 'choice').map((s) => has(s, 'selected')),
        [true, false, false],
    );
    power({ profile: null, profiles: [] });
    await settle();
    // Built on its own, a defined widget's root is in a box.
    assert_eq(picker.tree().children[0].visible, false);
    picker.dispose();
});

test('the power profile: its name and class; hidden without the daemon', async () => {
    power();
    await settle();
    const widget = on_bar(w.power_profile());
    assert_eq([texts(widget()), has(widget(), 'balanced')], [['Bal'], true]);
    assert_eq(with_class(widget(), 'tone-info').length, 1, 'the icon reads its meaning');
    power({ profile: 'performance', degraded: 'high-operating-temperature' });
    await settle();
    assert_eq([texts(widget()), has(widget(), 'performance')], [['Perf'], true]);
    assert_eq(has(widget(), 'degraded'), true);
    assert_eq(with_class(widget(), 'tone-warning').length, 1, 'caution while held back');
    assert_eq(
        widget().tooltip,
        'Power profile: Performance · held back (high operating temperature)\nClick to cycle · scroll to step',
    );
    power({ profile: 'performance' });
    await settle();
    assert_eq(
        [with_class(widget(), 'tone-accent').length, with_class(widget(), 'tone-danger').length],
        [1, 0],
        'performance on purpose is no alarm',
    );
    const named = on_bar(w.power_profile({ name: 'p', names: { performance: 'Fast' } }));
    assert_eq(texts(named()), ['Fast']);
    power({ profile: null, profiles: [] });
    await settle();
    assert_eq(widget().visible, false);
});

/** @param {Tree} t @returns {Tree | undefined} */
const button_in = (t) => (t.type === 'GtkButton' ? t : t.children.map(button_in).find(Boolean));

/** @param {Tree} t */
const click = (t) => host.emit(Number(button_in(t)?.id), 'clicked', null);

/** @param {{ tree: () => Tree }} menu */
const shown_actions = (menu) =>
    with_class(menu.tree(), 'power_action')
        .filter((r) => r.visible)
        .map((r) => ['lock', 'suspend', 'logout', 'reboot', 'power_off'].find((k) => has(r, k)));

test('the power menu offers what logind allows, or what has a command', async () => {
    power({ can: { suspend: false } });
    await settle();
    const logout = caps.quit ? ['logout'] : [];
    const menu = opened(() => dropdowns.power_menu());
    assert_eq(shown_actions(menu), ['lock', ...logout, 'reboot', 'power_off']);
    menu.dispose();
    const own = opened(() =>
        dropdowns.power_menu({ commands: { suspend: ['true'], logout: ['true'] } }),
    );
    assert_eq(shown_actions(own), ['lock', 'suspend', 'logout', 'reboot', 'power_off']);
    own.dispose();
    power({ logind: false });
    await settle();
    const none = opened(() => dropdowns.power_menu());
    assert_eq(shown_actions(none), logout, "without logind, only the compositor's log out");
    none.dispose();
});

test('the power menu locks at once; restart needs a second click', async () => {
    power();
    await settle();
    host.service_requests('power');
    const menu = opened(() => dropdowns.power_menu());
    const row = (/** @type {string} */ key) => with_class(menu.tree(), key)[0];
    const armed = (/** @type {string} */ key) => with_class(row(key), 'armed').length > 0;
    click(row('lock'));
    await settle();
    assert_eq(host.service_requests('power'), ['lock']);
    click(row('reboot'));
    await settle();
    assert_eq(host.service_requests('power'), [], 'armed, not run');
    assert_eq(armed('reboot'), true);
    assert_eq(button_in(row('reboot'))?.tooltip, 'Click again to restart');
    click(row('power_off'));
    await settle();
    assert_eq(armed('power_off'), true);
    click(row('power_off'));
    await settle();
    assert_eq(host.service_requests('power'), ['power_off']);
    assert_eq(armed('power_off'), false);
    menu.dispose();
});

test('the power menu with no action allowed shows its empty state', async () => {
    power({ logind: false });
    await settle();
    const menu = opened(() => dropdowns.power_menu({ commands: {} }));
    // Log out is the compositor's, which a test has none of: so no row is left.
    assert_eq(caps.quit, false, 'a test runs without the compositor, so log out is hidden too');
    const empty = () => with_class(menu.tree(), 'empty').filter((t) => t.type === 'GtkBox')[0];
    assert_eq([empty().visible, texts(empty()).includes('No power actions')], [true, true]);
    power();
    await settle();
    assert_eq(empty().visible, false, 'hidden once logind allows a row');
    menu.dispose();
});

test('the power menu: options are checked; the button and its menu free', async () => {
    const { message } = thrown(() => w.power_menu({ commands: { nap: ['true'] } }));
    assert_eq(message.includes('commands'), true, message);
    await assert_frees(() => w.power_menu());
    await assert_frees(() => dropdowns.power_menu());
});

test('the power profile: a source stands in for the daemon; freeing frees it', async () => {
    const source = {
        profile: state('balanced'),
        profiles: state(PROFILES),
        degraded: state(null),
    };
    const widget = on_bar(w.power_profile({ name: 'q', source }));
    assert_eq(texts(widget()), ['Bal']);
    source.profile.set('power-saver');
    await settle();
    assert_eq([texts(widget()), has(widget(), 'power-saver')], [['Saver'], true]);
    await assert_frees(() => w.power_profile({ source }));
    await assert_frees(() => w.power_profile());
});

test('stay awake: selected while on; nothing without caps.stay_awake; freeing frees it', async () => {
    const source = { stay_awake: state(false) };
    const widget = on_bar(w.stay_awake({ name: 's', source }));
    assert_eq([has(widget(), 'stay_awake'), has(widget(), 'selected')], [true, false]);
    source.stay_awake.set(true);
    await settle();
    assert_eq(has(widget(), 'selected'), true);
    assert_eq(on_bar(w.stay_awake({ name: 't' }))(), undefined, 'caps are all off in --test');
    await assert_frees(() => w.stay_awake({ source }));
    await assert_frees(() => w.stay_awake());
});

await run();
