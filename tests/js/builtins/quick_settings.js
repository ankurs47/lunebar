// w.quick_settings and its dropdown (builtins.md) over fake services: the tiles, the sliders and
// the profile picker it gathers, each hidden while its service can't fill it. Needs a display, so
// it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, settle, test, thrown, wait } from '../harness.js';

needs_display();

const WIFI = { id: '/AC/1', kind: 'wifi', name: 'Home', strength: 64, state: 'activated' };
const NETWORK = { primary: '/AC/1', links: [WIFI], networks: [], wifi_enabled: true };
const DISPLAYS = [{ id: 'backlight:intel', name: 'Panel', kind: 'backlight', level: 40 }];
const AUDIO = {
    available: true,
    default_sink: 'speakers',
    sinks: [{ id: 'speakers', name: 'Speakers', volume: 40 }],
};

/** @param {Record<string, unknown>} [changes] */
const network = (changes = {}) => host.fake_service('network', { ...NETWORK, ...changes });
/** @param {Record<string, unknown>} [changes] */
const audio = (changes = {}) => host.fake_service('audio', { ...AUDIO, ...changes });

network();
audio();
host.fake_service('brightness', { displays: DISPLAYS });
host.fake_service('power', {
    logind: true,
    profile: 'balanced',
    profiles: ['power-saver', 'balanced', 'performance'],
});
const PODS = { id: '00:11:22:33:44:55', name: 'Pods', paired: true, connected: true };
host.fake_service('bluetooth', { powered: true, devices: [PODS] });
const { dropdowns, state, w } = await import('lunebar');
const { assert_frees, has, on_bar, opened, texts, with_class } = await import('../tree.js');

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */

const can = { panel: true, dnd: true, history: false, dismiss: false, actions: false };
const notifications = () => ({ dnd: state(false), can: state(can), available: state(true) });
const no_adapter = /** @type {never} a fake with only what the tile reads */ ({
    available: state(false),
    powered: state(false),
    devices: state([]),
});

test('the gear builds on a bar', async () => {
    await settle();
    const widget = on_bar(w.quick_settings({ name: 'q' }));
    assert_eq(widget().visible, true);
});

test('source is an object of services, not a list', () => {
    assert_eq(thrown(() => w.quick_settings({ source: [] })).message.includes('source'), true);
});

test('the tiles switch Wi-Fi and do not disturb; the profiles and displays follow', async () => {
    await settle();
    const source = { notifications: notifications() };
    const panel = opened(() => dropdowns.quick_settings({ source }));
    const tiles = with_class(panel.tree(), 'tiles')[0];
    assert_eq(
        texts(tiles),
        ['Wi-Fi', 'Home', 'Bluetooth', 'Pods', 'Do not disturb', 'Off'],
        'no stay awake without the cap; each says what it is on for',
    );
    assert_eq(with_class(panel.tree(), 'power_profiles').length, 1, 'the profile picker');
    assert_eq(texts(panel.tree()).includes('Panel'), true, "a display's row");
    // Each tile is a `.tile` in the grid, its switch in it.
    const toggle = (/** @type {number} */ i) =>
        with_class(with_class(tiles, 'tile')[i], 'toggle')[0];
    assert_eq(with_class(tiles, 'tile').length, 3, 'every tile is a .tile');
    assert_eq(
        [has(toggle(0), 'selected'), has(toggle(1), 'selected'), has(toggle(2), 'selected')],
        [true, true, false],
    );
    source.notifications.dnd.set(true);
    await settle();
    const lit = with_class(with_class(panel.tree(), 'tile')[2], 'toggle')[0];
    assert_eq(has(lit, 'selected'), true, 'do not disturb switches on');
    assert_eq(texts(lit), ['Do not disturb', 'Pop-ups silenced']);
    network({ links: [] });
    host.fake_service('bluetooth', { powered: false, devices: [PODS] });
    await settle();
    assert_eq(texts(with_class(panel.tree(), 'tiles')[0]).slice(0, 4), [
        'Wi-Fi',
        'Not connected',
        'Bluetooth',
        'Off',
    ]);
    panel.dispose();
    network();
    host.fake_service('bluetooth', { powered: true, devices: [PODS] });
});

/** @param {{ tree(): Tree }} panel */
const wifi_chevron = (panel) => {
    const split = with_class(panel.tree(), 'split')[0];
    return /** @type {Tree} */ (split.children.find((c) => c.type === 'GtkButton'));
};

/** Past a drawer's slide shut, when it's freed. */
const slid = async () => {
    await wait(300);
    await settle();
};

/** @param {Tree} button */
const click = (button) =>
    host.emit(/** @type {number} a widget JS made */ (button.id), 'clicked', null);

test("the Wi-Fi tile's chevron opens the networks, built only while open", async () => {
    network({ networks: [{ ssid: 'Home', strength: 64, security: 'wpa2', active: true }] });
    await settle();
    const source = { notifications: notifications() };
    const panel = opened(() => dropdowns.quick_settings({ source }));
    const lists = () => with_class(panel.tree(), 'wifi_networks').length;
    assert_eq([wifi_chevron(panel).visible, lists()], [true, 0]);
    click(wifi_chevron(panel));
    await settle();
    assert_eq(texts(panel.tree()).includes('Home'), true, 'the network in range');
    // Across the grid, right under the radios' line and over the other switches'.
    // By row: GTK's child order isn't the cells' order.
    const cells = with_class(panel.tree(), 'tiles')[0]
        .children.filter((c) => c.visible)
        .map((c) => [has(c, 'drawer') ? 'drawer' : texts(c)[0], c.cell])
        .sort(([, a], [, b]) => {
            const [p, q] = /** @type {{ row: number, column: number }[]} */ ([a, b]);
            return p.row - q.row || p.column - q.column;
        });
    // The shut Bluetooth drawer, hidden, holds row 2; GTK spaces no line with nothing shown.
    assert_eq(cells, [
        ['Wi-Fi', { column: 0, row: 0, width: 1 }],
        ['Bluetooth', { column: 1, row: 0, width: 1 }],
        ['drawer', { column: 0, row: 1, width: 2 }],
        ['Do not disturb', { column: 0, row: 3, width: 2 }],
    ]);
    click(wifi_chevron(panel));
    await settle();
    assert_eq(lists(), 1, 'closing: kept while it slides shut');
    await slid();
    assert_eq(lists(), 0, 'closed: freed');
    network({ wifi_enabled: false });
    await settle();
    assert_eq(wifi_chevron(panel).visible, false, 'no chevron with the radio off');
    panel.dispose();
    network();
});

test('the networks are freed while the radio is off', async () => {
    network({ networks: [{ ssid: 'Home', strength: 64, security: 'wpa2', active: true }] });
    await settle();
    const panel = opened(() => dropdowns.quick_settings({ source: {} }));
    const lists = () => with_class(panel.tree(), 'wifi_networks').length;
    click(wifi_chevron(panel));
    await settle();
    assert_eq(lists(), 1, 'open');
    network({ wifi_enabled: false });
    await slid();
    assert_eq(lists(), 0, 'freed with the radio off');
    network();
    await slid();
    assert_eq(lists(), 0, 'the radio back on, from elsewhere: the drawer stays shut');
    click(wifi_chevron(panel));
    await settle();
    assert_eq(lists(), 1, 'opened again');
    network({ has_wifi: false });
    await slid();
    assert_eq(lists(), 0, 'freed with the Wi-Fi hardware gone');
    panel.dispose();
    network();
});

test("the Wi-Fi tile's icon is the Wi-Fi link's, with Ethernet first", async () => {
    const { wifi_icon } = await import('lunebar:/builtins/quick_settings.js');
    const link = (/** @type {string} */ kind, /** @type {number | null} */ strength) => ({
        kind: state(kind),
        strength: state(strength),
    });
    const of = (/** @type {unknown[]} */ links) =>
        /** @type {{ value: unknown }} */ (
            wifi_icon(/** @type {never} a fake with only links */ ({ links: state(links) }))
        ).value;
    assert_eq(of([link('ethernet', null), link('wifi', 100)]), 'wifi_strength_4');
    assert_eq(of([link('ethernet', null)]), 'wifi_strength_0', 'on but joined to nothing');
});

test("the Bluetooth tile's chevron opens the devices; only a search scans", async () => {
    host.service_configure('bluetooth', { linger: 0 });
    await settle();
    const panel = opened(() => dropdowns.quick_settings({ source: {} }));
    const chevron = () => {
        const split = with_class(panel.tree(), 'split')[1];
        return /** @type {Tree} */ (split.children.find((c) => c.type === 'GtkButton'));
    };
    const drawers = () => with_class(panel.tree(), 'bluetooth_devices').length;
    assert_eq([chevron().visible, drawers()], [true, 0]);
    click(chevron());
    await settle();
    assert_eq(texts(with_class(panel.tree(), 'bluetooth_devices')[0]), [
        'Devices',
        'Pods',
        'Connected',
    ]);
    assert_eq(host.service_following('bluetooth').discovery, false);
    click(with_class(panel.tree(), 'search')[0]);
    await settle();
    assert_eq(host.service_following('bluetooth').discovery, true, 'searching');
    click(chevron());
    await settle();
    await slid();
    assert_eq(
        [drawers(), host.service_following('bluetooth').discovery],
        [0, false],
        'closed: freed',
    );
    host.fake_service('bluetooth', { powered: false, devices: [PODS] });
    await settle();
    assert_eq(chevron().visible, false, 'no chevron while off');
    panel.dispose();
    host.fake_service('bluetooth', { powered: true, devices: [PODS] });
});

test('an odd last tile takes its whole line; an even count fills both columns', async () => {
    await settle();
    const quiet = { ...notifications(), can: state({ ...can, dnd: false }) };
    const source = { notifications: notifications() };
    const panel = opened(() => dropdowns.quick_settings({ source }));
    const tiles = with_class(panel.tree(), 'tiles')[0];
    /** @param {Tree} grid */
    const widths = (grid) =>
        with_class(grid, 'tile').map((t) => [texts(t)[0], t.cell?.column, t.cell?.width]);
    assert_eq(
        widths(tiles),
        [
            ['Wi-Fi', 0, 1],
            ['Bluetooth', 1, 1],
            ['Do not disturb', 0, 2],
        ],
        'three: the last across both columns',
    );
    panel.dispose();
    const two = opened(() => dropdowns.quick_settings({ source: { notifications: quiet } }));
    assert_eq(
        widths(with_class(two.tree(), 'tiles')[0]),
        [
            ['Wi-Fi', 0, 1],
            ['Bluetooth', 1, 1],
        ],
        'two: side by side',
    );
    two.dispose();
});

test('a tile is hidden while its service can not switch it', async () => {
    await settle();
    const no_wifi = { has_wifi: state(false), wifi_enabled: state(false) };
    const quiet = { ...notifications(), can: state({ ...can, dnd: false }) };
    const panel = opened(() =>
        dropdowns.quick_settings({
            source: { notifications: quiet, network: no_wifi, bluetooth: no_adapter },
        }),
    );
    const tiles = with_class(panel.tree(), 'tiles')[0];
    assert_eq(tiles.children.filter((t) => t.visible).length, 0, 'no Wi-Fi, no do-not-disturb');
    assert_eq(tiles.visible, false, 'no tiles, no empty grid');
    panel.dispose();
});

test('the Sound and Display sections hide while their services have nothing', async () => {
    audio({ available: false });
    host.fake_service('brightness', { displays: [] });
    await settle();
    const panel = opened(() => dropdowns.quick_settings({ source: {} }));
    const captions = () =>
        with_class(panel.tree(), 'section')
            .filter((s) => s.visible)
            .flatMap((s) => texts(s).slice(0, 1));
    assert_eq(captions().includes('Sound'), false, 'no audio server');
    assert_eq(captions().includes('Display'), false, 'no display');
    panel.dispose();
    audio();
    host.fake_service('brightness', { displays: DISPLAYS });
});

test('the mixer sits in Sound flat; a tile that is on is lit and says so', async () => {
    await settle();
    const source = { notifications: notifications() };
    const panel = opened(() => dropdowns.quick_settings({ source }));
    const [mixer] = with_class(panel.tree(), 'mixer');
    const inner = with_class(mixer, 'section');
    assert_eq(inner.length > 0 && inner.every((s) => has(s, 'flat')), true, 'no card in a card');
    const [wifi, , dnd] = with_class(panel.tree(), 'tile');
    assert_eq([has(wifi, 'on'), has(dnd, 'on')], [true, false]);
    const tip = (/** @type {Tree} */ t) => with_class(t, 'toggle')[0].tooltip;
    assert_eq(tip(dnd), 'Do not disturb is off · Click to turn it on');
    source.notifications.dnd.set(true);
    await settle();
    const lit = with_class(panel.tree(), 'tile')[2];
    assert_eq([has(lit, 'on'), tip(lit)], [true, 'Do not disturb is on · Click to turn it off']);
    panel.dispose();
});

test('with no service at all, the empty state', async () => {
    audio({ available: false });
    host.fake_service('brightness', { displays: [] });
    host.fake_service('power', { logind: false, profiles: [] });
    await settle();
    const no_wifi = { has_wifi: state(false), wifi_enabled: state(false) };
    const quiet = { ...notifications(), can: state({ ...can, dnd: false }) };
    const panel = opened(() =>
        dropdowns.quick_settings({
            source: { notifications: quiet, network: no_wifi, bluetooth: no_adapter },
        }),
    );
    const [empty] = with_class(panel.tree(), 'empty');
    assert_eq([empty.visible, texts(empty)[0]], [true, 'Nothing to set']);
    panel.dispose();
    audio();
    host.fake_service('brightness', { displays: DISPLAYS });
    host.fake_service('power', {
        logind: true,
        profile: 'balanced',
        profiles: ['power-saver', 'balanced', 'performance'],
    });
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
