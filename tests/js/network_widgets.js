// w.network and its dropdown (builtins.md) over a fake NetworkManager: the name and states as
// classes, the VPN lock, offline and Wi-Fi off, hidden while NetworkManager isn't running, and the
// dropdown's sections. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test } from './harness.js';

needs_display();

const WIFI = {
    id: '/AC/1',
    kind: 'wifi',
    name: 'Home',
    device: 'wlan0',
    strength: 64,
    addresses: ['192.168.1.20/24'],
    gateway: '192.168.1.1',
    dns: ['1.1.1.1', '9.9.9.9'],
    hw_address: 'AA:BB',
};
const VPN = { id: '/AC/2', kind: 'vpn', name: 'Work' };
const BASE = {
    primary: '/AC/1',
    links: [WIFI],
    networks: [
        { ssid: 'Home', strength: 64, security: 'wpa2', active: true, known: true },
        { ssid: 'Cafe', strength: 80, security: 'open' },
        { ssid: 'Office', strength: 50, security: 'wpa2', known: true },
    ],
    connections: [{ id: 'u-work', name: 'Work', kind: 'vpn' }],
    rx_rate: 1500,
    tx_rate: 200,
};

/** @param {Record<string, unknown>} [changes] */
const send = (changes = {}) => host.fake_network({ ...BASE, ...changes });

send();
const { dropdowns, w } = await import('lunebar');
const { bar_specs, build_content } = await import('lunebar:/lunebar/bars.js');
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

// First, before other tests' widgets hold feeds.
test('the bar runs the state feed; the open dropdown adds networks and rates', async () => {
    host.service_configure('network', { linger: 0 });
    send();
    await settle();
    on_bar(w.network({ name: 'feeds' }));
    await settle();
    assert_eq(host.network_following(), { state: true, networks: false, rates: false });
    const owner = new Owner(current_owner());
    build(
        owner.run(() => dropdowns.network()),
        new Mount({ output, bar: 'main', owner }),
    );
    assert_eq(host.network_following(), { state: true, networks: true, rates: true });
    owner.dispose();
    await settle();
    assert_eq(host.network_following(), { state: true, networks: false, rates: false });
});

test('the connection on the bar, its kind and states as classes', async () => {
    send();
    await settle();
    const widget = on_bar(w.network({ name: 'a', label: true }));
    assert_eq([widget().visible, texts(widget())], [true, ['Home']]);
    assert_eq(
        [has(widget(), 'wifi'), has(widget(), 'vpn'), has(widget(), 'limited')],
        [true, false, false],
    );
    assert_eq(widget().children.length, 2, 'the icon and the name');
    send({ links: [WIFI, VPN], connectivity: 'portal' });
    await settle();
    assert_eq([has(widget(), 'vpn'), has(widget(), 'limited')], [true, true]);
    // A VPN swaps the icon for one with the lock drawn in: nothing is added beside it.
    assert_eq(widget().children.length, 2);
    send({ links: [{ ...WIFI, kind: 'ethernet', name: 'Wired' }] });
    await settle();
    assert_eq([texts(widget()), has(widget(), 'ethernet')], [['Wired'], true]);
});

test('offline, Wi-Fi off, and hidden without NetworkManager', async () => {
    send({ links: [], primary: null });
    await settle();
    const widget = on_bar(w.network({ name: 'b', label: true }));
    assert_eq([texts(widget()), has(widget(), 'disconnected')], [['offline'], true]);
    send({ links: [], primary: null, wifi_enabled: false });
    await settle();
    assert_eq([texts(widget()), has(widget(), 'off')], [['Wi-Fi off'], true]);
    send({ available: false });
    await settle();
    assert_eq(widget().visible, false);
});

test('an icon only by default; label: true adds the name, a format its own text', async () => {
    send();
    await settle();
    assert_eq(texts(on_bar(w.network({ name: 'c' }))()), []);
    // A format shows without `label: true`.
    const formatted = w.network({
        name: 'd',
        format: (/** @type {{ strength: number }} */ l) => `${l.strength}%`,
    });
    assert_eq(texts(on_bar(formatted)()), ['64%']);
});

test('the dropdown: header, connection, VPN, networks (saved first), settings', async () => {
    send();
    await settle();
    const owner = new Owner(current_owner());
    const widget = build(
        owner.run(() => dropdowns.network()),
        new Mount({ output, bar: 'main', owner }),
    );
    const tree = () => /** @type {Tree} */ (host.inspect(widget.id));
    const section = (/** @type {string} */ c) => texts(with_class(tree(), c)[0]);
    assert_eq(texts(with_class(tree(), 'header')[0]), ['Home']);
    assert_eq(section('connection'), [
        'Connection',
        'IP',
        '192.168.1.20/24',
        'Gateway',
        '192.168.1.1',
        'DNS',
        '1.1.1.1, 9.9.9.9',
        'MAC',
        'AA:BB',
        '↓ 1.5 KB/s',
        '↑ 200 B/s',
    ]);
    assert_eq(section('vpns'), ['VPN', 'Work']);
    // One list: connected first, then saved (Office, though weaker than Cafe), then the rest.
    assert_eq(section('wifi_networks'), [
        'Networks',
        'Home',
        'Connected',
        'Office',
        '50%',
        'Cafe',
        '80%',
    ]);
    const rows = with_class(tree(), 'network');
    assert_eq(
        rows.map((r) => [has(r, 'active'), has(r, 'known'), with_class(r, 'saved')[0].visible]),
        [
            [true, true, true],
            [false, true, true],
            [false, false, false],
        ],
    );
    assert_eq(texts(with_class(tree(), 'editor')[0]), ['Network settings']);
    assert_eq(with_class(tree(), 'disconnect').length, 0);
    send({ wifi_enabled: false, links: [], primary: null });
    await settle();
    assert_eq(
        [with_class(tree(), 'wifi_networks')[0].visible, texts(with_class(tree(), 'header')[0])],
        [false, ['Wi-Fi off']],
    );
    owner.dispose();
});

test('the parts work on their own', async () => {
    send();
    await settle();
    const owner = new Owner(current_owner());
    const mount = new Mount({ output, bar: 'main', owner });
    const built = (/** @type {() => any} */ make) =>
        /** @type {Tree} */ (host.inspect(build(owner.run(make), mount).id));
    assert_eq(texts(built(() => dropdowns.wifi_networks())).slice(0, 2), ['Networks', 'Home']);
    assert_eq(texts(built(() => dropdowns.vpn_profiles())), ['VPN', 'Work']);
    assert_eq(texts(built(() => dropdowns.network_connection()))[0], 'Connection');
    owner.dispose();
});

test('editor: null drops the settings button', async () => {
    send();
    await settle();
    const owner = new Owner(current_owner());
    const widget = build(
        owner.run(() => dropdowns.network({ editor: null })),
        new Mount({ output, bar: 'main', owner }),
    );
    assert_eq(with_class(/** @type {Tree} */ (host.inspect(widget.id)), 'editor').length, 0);
    owner.dispose();
});

await run();
