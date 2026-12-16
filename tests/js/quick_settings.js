// w.quick_settings and its dropdown (builtins.md) over fake services: the tiles, the sliders and
// the profile picker it gathers, each hidden while its service can't fill it. Needs a display, so
// it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test } from './harness.js';

needs_display();

const WIFI = { id: '/AC/1', kind: 'wifi', name: 'Home', strength: 64, state: 'activated' };
const NETWORK = { primary: '/AC/1', links: [WIFI], networks: [], wifi_enabled: true };
const DISPLAYS = [{ id: 'backlight:intel', name: 'Panel', kind: 'backlight', level: 40 }];

/** @param {Record<string, unknown>} [changes] */
const network = (changes = {}) => host.fake_network({ ...NETWORK, ...changes });

network();
host.fake_brightness({ displays: DISPLAYS });
host.fake_power({
    logind: true,
    profile: 'balanced',
    profiles: ['power-saver', 'balanced', 'performance'],
});
const { dropdowns, state, w } = await import('lunebar');
const { assert_frees, has, on_bar, opened, texts, with_class } = await import('./tree.js');

/** @typedef {import('lunebar:/lunebar/host_functions.js').Inspected} Tree */

const can = { panel: true, dnd: true, history: false, dismiss: false, actions: false };
const notifications = () => ({ dnd: state(false), can: state(can), available: state(true) });

test('the gear builds on a bar', async () => {
    await settle();
    const widget = on_bar(w.quick_settings({ name: 'q' }));
    assert_eq(widget().visible, true);
});

test('the tiles switch Wi-Fi and do not disturb; the profiles and displays follow', async () => {
    await settle();
    const source = { notifications: notifications() };
    const panel = opened(() => dropdowns.quick_settings({ source }));
    const tiles = with_class(panel.tree(), 'tiles')[0];
    assert_eq(texts(tiles), ['Wi-Fi', 'Do not disturb'], 'no stay awake without the cap');
    assert_eq(with_class(panel.tree(), 'power_profiles').length, 1, 'the profile picker');
    assert_eq(texts(panel.tree()).includes('Panel'), true, "a display's row");
    // Each tile is in the flow's slot.
    const tile = (/** @type {number} */ i) =>
        with_class(panel.tree(), 'tiles')[0].children[i].children[0];
    const wifi_on = with_class(tile(0), 'toggle')[0];
    assert_eq([has(wifi_on, 'selected'), has(tile(1), 'selected')], [true, false]);
    source.notifications.dnd.set(true);
    await settle();
    const lit = tile(1);
    assert_eq(has(lit, 'selected'), true, 'do not disturb lights its tile');
    panel.dispose();
});

test("the Wi-Fi tile's chevron unfolds the networks, built only while shown", async () => {
    network({ networks: [{ ssid: 'Home', strength: 64, security: 'wpa2', active: true }] });
    await settle();
    const panel = opened(() => dropdowns.quick_settings({ source: {} }));
    const wifi = () => with_class(panel.tree(), 'wifi')[0];
    const chevron = /** @type {Tree} */ (wifi().children.find((c) => c.type === 'GtkButton'));
    assert_eq([chevron.visible, with_class(panel.tree(), 'wifi_networks').length], [true, 0]);
    host.emit(/** @type {number} a widget JS made */ (chevron.id), 'clicked', null);
    await settle();
    assert_eq(texts(panel.tree()).includes('Home'), true, 'the network in range');
    host.emit(/** @type {number} a widget JS made */ (chevron.id), 'clicked', null);
    await settle();
    assert_eq(with_class(panel.tree(), 'wifi_networks').length, 0, 'folded: freed');
    network({ wifi_enabled: false });
    await settle();
    assert_eq(wifi().children[1].visible, false, 'no chevron with the radio off');
    panel.dispose();
    network();
});

test('a tile is hidden while its service can not switch it', async () => {
    await settle();
    const no_wifi = { has_wifi: state(false), wifi_enabled: state(false) };
    const quiet = { ...notifications(), can: state({ ...can, dnd: false }) };
    const panel = opened(() =>
        dropdowns.quick_settings({ source: { notifications: quiet, network: no_wifi } }),
    );
    const shown = with_class(panel.tree(), 'tiles')[0].children.filter((t) => t.visible);
    assert_eq(shown.length, 0, 'no Wi-Fi hardware, no do-not-disturb');
    panel.dispose();
});

test('freeing frees the widget and the panel', async () => {
    // The first build starts the services' feeds, which stay up after it.
    opened(() => dropdowns.quick_settings()).dispose();
    await assert_frees(() => w.quick_settings());
    await assert_frees(() =>
        dropdowns.quick_settings({ source: { notifications: notifications() } }),
    );
});

await run();
