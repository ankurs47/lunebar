// svc.network (services.md) over a fake NetworkManager: fields and live items, the feeds leased
// while read, the Wi-Fi radio as a writable field, and the async methods: they resolve when the
// operation does, reject with its reason, and reject with an AbortError when their owner goes.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, run, settle, test } from './harness.js';

const LINK = {
    id: '/AC/1',
    kind: 'wifi',
    name: 'Home',
    device: 'wlan0',
    strength: 64,
    addresses: ['192.168.1.20/24'],
    gateway: '192.168.1.1',
    dns: ['1.1.1.1'],
    hw_address: 'AA:BB',
};
const SNAPSHOT = {
    state: 'connected',
    connectivity: 'full',
    primary: '/AC/1',
    links: [LINK],
    networks: [
        { ssid: 'Home', strength: 64, security: 'wpa2', band: '5', active: true, known: true },
        { ssid: 'Cafe', strength: 80, security: 'open', band: '2.4' },
        { ssid: 'Neighbour', strength: 40, security: 'wpa3', band: '5' },
    ],
    connections: [
        { id: 'u-home', name: 'Home', kind: 'wifi', active: true },
        { id: 'u-work', name: 'Work', kind: 'vpn' },
    ],
};

host.fake_network(SNAPSHOT);
const { effect, svc } = await import('lunebar');
const { current_owner, Owner } = await import('lunebar:/lunebar/owner.js');
const { format_rate, reason } = await import('lunebar:/lunebar/builtins/network_details.js');
const { summary } = await import('lunebar:/lunebar/builtins/network.js');
host.service_configure('network', { linger: 0 });
const n = svc.network;

/** @param {() => unknown} fn */
function reading(fn) {
    const owner = new Owner(current_owner());
    owner.run(() => effect(fn));
    return () => owner.dispose();
}

/** @param {Promise<unknown>} p */
async function rejection(p) {
    try {
        await p;
    } catch (e) {
        return e instanceof Error ? `${e.name}: ${e.message}` : String(e);
    }
    return 'resolved';
}

// First: a peek touches a feed for a few seconds.
test('each feed runs while its fields are read', async () => {
    assert_eq(host.network_following(), { state: false, networks: false, rates: false });
    const state = reading(() => n.state.get());
    const networks = reading(() => n.networks.get());
    assert_eq(host.network_following(), { state: true, networks: true, rates: false });
    const rates = reading(() => n.rx_rate.get());
    assert_eq(host.network_following().rates, true);
    for (const stop of [state, networks, rates]) stop();
    await settle();
    assert_eq(host.network_following(), { state: false, networks: false, rates: false });
});

test('the primary link and networks are live items', () => {
    const primary = n.primary.peek();
    assert_eq(
        [primary.id, primary.name.peek(), primary.addresses.peek()],
        ['/AC/1', 'Home', ['192.168.1.20/24']],
    );
    assert_eq(n.links.peek()[0], primary);
    const ids = n.networks.peek().map((/** @type {{ id: string }} */ w) => w.id);
    assert_eq(ids, ['Home', 'Cafe', 'Neighbour']);
    assert_eq(n.connections.peek()[1].kind.peek(), 'vpn');
});

test('joining resolves when connected, or rejects with the reason', async () => {
    host.network_requests();
    const [, cafe, neighbour] = n.networks.peek();
    await cafe.join();
    assert_eq(cafe.active.peek(), true);
    assert_eq(await rejection(neighbour.join()), 'Error: network: join: needs a password');
    await neighbour.join({ password: 'hunter22' });
    assert_eq(host.network_requests(), [
        'Join { ssid: "Cafe", password: None }',
        'Join { ssid: "Neighbour", password: None }',
        'Join { ssid: "Neighbour", password: Some("hunter22") }',
    ]);
});

test('scan, profiles and links', async () => {
    host.fake_network(SNAPSHOT);
    host.network_requests();
    await n.scan();
    const work = n.connections.peek()[1];
    await work.activate();
    assert_eq(work.active.peek(), true);
    await work.deactivate();
    await n.primary.peek().deactivate();
    assert_eq(n.primary.peek(), null);
    assert_eq(host.network_requests(), [
        'Scan',
        'Activate("u-work")',
        'DeactivateProfile("u-work")',
        'Deactivate("/AC/1")',
    ]);
});

test('an async call rejects with an AbortError when its owner goes first', async () => {
    host.fake_network(SNAPSHOT);
    const owner = new Owner(current_owner());
    const call = owner.run(() => n.scan());
    owner.dispose();
    assert_eq((await rejection(call)).startsWith('AbortError'), true);
});

test('the Wi-Fi radio is a writable field', async () => {
    host.network_requests();
    n.wifi_enabled.set(false);
    await settle();
    assert_eq(host.network_requests(), ['SetWifi(false)']);
    assert_eq(n.wifi_enabled.peek(), false);
});

test('the tooltip escapes names for markup', async () => {
    host.fake_network({
        ...SNAPSHOT,
        links: [
            { ...LINK, name: 'AT&T <5G>' },
            { id: '/AC/2', kind: 'vpn', name: 'R&D' },
        ],
        connectivity: 'portal',
    });
    await settle();
    assert_eq(
        summary(n),
        'Wi-Fi · AT&#38;T &#60;5G&#62; · signal 64% · VPN R&#38;D · sign-in needed',
    );
});

test('rates and reasons read well', () => {
    assert_eq(
        [format_rate(12), format_rate(1234), format_rate(345_678), format_rate(1_200_000)],
        ['12 B/s', '1.2 KB/s', '346 KB/s', '1.2 MB/s'],
    );
    assert_eq(format_rate(Number.NaN), '—');
    assert_eq(reason(new Error('network: join: needs a password')), 'needs a password');
});

await run();
