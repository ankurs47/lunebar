// w.network and its dropdown (builtins.md) over a fake NetworkManager: the name and states as
// classes, the VPN lock, offline and Wi-Fi off, hidden while NetworkManager isn't running, and the
// dropdown's sections. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, settle, test } from '../harness.js';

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
const send = (changes = {}) => host.fake_service('network', { ...BASE, ...changes });

send();
const { dropdowns, w } = await import('lunebar');
const { has, on_bar, opened, texts, with_class } = await import('../tree.js');

// First, before other tests' widgets hold feeds.
test('the bar runs the state feed; the open dropdown adds networks and rates', async () => {
    host.service_configure('network', { linger: 0 });
    send();
    await settle();
    on_bar(w.network({ name: 'feeds' }));
    await settle();
    assert_eq(host.service_following('network'), { state: true, networks: false, rates: false });
    const open = opened(() => dropdowns.network());
    await settle();
    assert_eq(host.service_following('network'), { state: true, networks: true, rates: true });
    open.dispose();
    await settle();
    assert_eq(host.service_following('network'), { state: true, networks: false, rates: false });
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
    assert_eq([texts(widget()), has(widget(), 'disconnected')], [['Offline'], true]);
    assert_eq(widget().tooltip, 'Offline\nClick to see the connection and networks around');
    send({ links: [], primary: null, state: 'connecting' });
    await settle();
    assert_eq(
        [texts(widget()), has(widget(), 'connecting'), has(widget(), 'disconnected')],
        [['Connecting…'], true, false],
    );
    assert_eq(
        [has(widget(), 'emphasis-muted'), with_class(widget(), 'tone-info').length],
        [false, 1],
        'connecting has its own look, not offline’s',
    );
    send({ links: [], primary: null, state: 'connecting', wifi_enabled: false });
    await settle();
    assert_eq(
        [texts(widget()), has(widget(), 'connecting'), has(widget(), 'off')],
        [['Connecting…'], true, false],
        'a cable connecting with Wi-Fi off',
    );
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
        format: (/** @type {Record<string, any>} */ l) => `${l.strength.get()}%`,
    });
    assert_eq(texts(on_bar(formatted)()), ['64%']);
});

test('the dropdown: header, connection, VPN, networks (saved first), settings', async () => {
    send();
    await settle();
    const open = opened(() => dropdowns.network());
    const { tree } = open;
    const section = (/** @type {string} */ c) => texts(with_class(tree(), c)[0]);
    assert_eq(texts(with_class(tree(), 'header')[0]), ['Home']);
    assert_eq(section('connection'), [
        'Connection',
        'IP',
        '192.168.1.20/24',
        'Gateway',
        '192.168.1.1',
        'DNS',
        '1.1.1.1\n9.9.9.9',
        'MAC',
        'AA:BB',
        '↓ 1.5 KB/s',
        '↑ 200 B/s',
    ]);
    const dns = with_class(with_class(tree(), 'connection')[0], 'value')[2];
    assert_eq(
        [dns.text, dns.ellipsized],
        ['1.1.1.1\n9.9.9.9', false],
        'a value per line, never cut',
    );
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
    open.dispose();
});

test('the parts work on their own', async () => {
    send();
    await settle();
    const parts = [
        opened(() => dropdowns.wifi_networks()),
        opened(() => dropdowns.vpn_profiles()),
        opened(() => dropdowns.network_connection()),
    ];
    const [wifi, vpn, connection] = parts.map((p) => texts(p.tree()));
    assert_eq(wifi.slice(0, 2), ['Networks', 'Home']);
    assert_eq(vpn, ['VPN', 'Work']);
    assert_eq(connection[0], 'Connection');
    for (const p of parts) p.dispose();
});

test('a click joins a network; a failure shows its reason under the row', async () => {
    const locked = { ssid: 'Locked', strength: 30, security: 'wpa2' };
    send({ networks: [...BASE.networks, locked] });
    await settle();
    const open = opened(() => dropdowns.wifi_networks());
    /** @param {string} ssid */
    const row = (ssid) => {
        const found = with_class(open.tree(), 'network').find((r) => texts(r).includes(ssid));
        if (!found) throw new Error(`no row for ${ssid}`);
        return found;
    };
    /** @param {string} ssid */
    const click = (ssid) => {
        const [button] = row(ssid).children;
        host.emit(/** @type {number} a widget JS made */ (button.id), 'clicked', null);
    };
    click('Locked');
    await settle();
    assert_eq(texts(row('Locked')).includes('Needs a password: use the editor'), true);
    host.service_requests('network');
    click('Cafe');
    await settle();
    assert_eq(host.service_requests('network'), ['Join { ssid: "Cafe", password: None }']);
    open.dispose();
});

test('the strength sits at the row end; the rates keep their width', async () => {
    send();
    await settle();
    const open = opened(() => dropdowns.network());
    const [strength] = with_class(open.tree(), 'strength').filter((s) => s.visible);
    assert_eq(strength.xalign, 1);
    const rates = with_class(open.tree(), 'rates')[0].children;
    assert_eq(
        rates.map((r) => host.get(/** @type {number} a widget JS made */ (r.id), 'width_chars')),
        [12, 12],
    );
    open.dispose();
});

test('an empty scan says so, not "Scanning…"', async () => {
    send({ networks: [] });
    await settle();
    const open = opened(() => dropdowns.wifi_networks());
    await settle();
    assert_eq(texts(open.tree()), ['Networks', 'No networks in range']);
    open.dispose();
});

test('a VPN row is an item with its switch; no error line without an error', async () => {
    send();
    await settle();
    const open = opened(() => dropdowns.vpn_profiles());
    const [vpn] = with_class(open.tree(), 'vpn');
    assert_eq(has(vpn, 'item'), true);
    const errors = with_class(vpn, 'error');
    assert_eq(
        errors.every((e) => !e.visible),
        true,
        'the error line hides while there is none',
    );
    const [toggle] = with_class(vpn, 'trailing')[0].children;
    assert_eq([toggle.type, toggle.tooltip], ['GtkSwitch', 'Connect Work']);
    open.dispose();
});

test('editor: null drops the settings button', async () => {
    send();
    await settle();
    const open = opened(() => dropdowns.network({ editor: null }));
    assert_eq(with_class(open.tree(), 'editor').length, 0);
    open.dispose();
});

await run();
