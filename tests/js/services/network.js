// svc.network (services.md) over a fake NetworkManager: fields and live items, the feeds leased
// while read, the Wi-Fi radio as a writable field, and the async methods: they resolve when the
// operation does, reject with its reason, and reject with an AbortError when their owner goes.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, present, reading, rejection, run, settle, test, thrown } from '../harness.js';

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

host.fake_service('network', SNAPSHOT);
const { format, icon, svc } = await import('lunebar');
const { current_owner, Owner } = await import('lunebar:/lunebar/reactive/owner.js');
const { switch_vpn } = await import('lunebar:/builtins/network/vpn.js');
const { ordered } = await import('lunebar:/builtins/network/wifi.js');
const { link_icon, summary } = await import('lunebar:/builtins/network/shared.js');
const { run_task } = await import('lunebar:/lunebar/reactive/task.js');
host.service_configure('network', { linger: 0 });
const n = svc.network;
// Generators run as tasks of an owner, as a switch runs its on_toggle.
const tasks = new Owner(current_owner());

// First: a peek touches a feed for a few seconds.
test('each feed runs while its fields are read', async () => {
    assert_eq(host.service_following('network'), { state: false, networks: false, rates: false });
    const state = reading(() => n.state.get());
    const networks = reading(() => n.networks.get());
    await settle();
    assert_eq(host.service_following('network'), { state: true, networks: true, rates: false });
    const rates = reading(() => n.rx_rate.get());
    await settle();
    assert_eq(host.service_following('network').rates, true);
    for (const stop of [state, networks, rates]) stop();
    await settle();
    assert_eq(host.service_following('network'), { state: false, networks: false, rates: false });
});

test('the primary link and networks are live items', () => {
    const primary = present(n.primary.peek());
    assert_eq(
        [primary.id, primary.name.peek(), primary.addresses.peek()],
        ['/AC/1', 'Home', ['192.168.1.20/24']],
    );
    assert_eq(n.links.peek()[0], primary);
    const ids = n.networks.peek().map((/** @type {{ id: string }} */ w) => w.id);
    assert_eq(ids, ['Home', 'Cafe', 'Neighbour']);
    assert_eq(n.connections.peek()[1].kind.peek(), 'vpn');
});

test("join's unknown options throw at the call", () => {
    const [, , neighbour] = n.networks.peek();
    assert_eq(
        // @ts-expect-error: a misspelt option, on purpose
        thrown(() => neighbour.join({ pasword: 'x' })).message,
        "network.join: 'pasword' is not an option (did you mean 'password'?)",
    );
});

test('joining resolves when connected, or rejects with the reason', async () => {
    host.service_requests('network');
    const [, cafe, neighbour] = n.networks.peek();
    await cafe.join();
    assert_eq(cafe.active.peek(), true);
    assert_eq((await rejection(neighbour.join())).message, 'network: join: needs a password');
    await neighbour.join({ password: 'hunter22' });
    assert_eq(host.service_requests('network'), [
        'Join { ssid: "Cafe", password: None }',
        'Join { ssid: "Neighbour", password: None }',
        'Join { ssid: "Neighbour", password: Some("hunter22") }',
    ]);
});

test('scan, profiles and links', async () => {
    host.fake_service('network', SNAPSHOT);
    host.service_requests('network');
    await n.scan();
    const work = n.connections.peek()[1];
    await work.activate();
    assert_eq(work.active.peek(), true);
    await work.deactivate();
    await present(n.primary.peek()).deactivate();
    assert_eq(n.primary.peek(), null);
    assert_eq(host.service_requests('network'), [
        'Scan',
        'Activate("u-work")',
        'DeactivateProfile("u-work")',
        'Deactivate("/AC/1")',
    ]);
});

test('an async call rejects with an AbortError when its owner goes first', async () => {
    host.fake_service('network', SNAPSHOT);
    const owner = new Owner(current_owner());
    const call = owner.run(() => n.scan());
    owner.dispose();
    assert_eq((await rejection(call)).name, 'AbortError');
});

test('the Wi-Fi radio is a writable field', async () => {
    host.service_requests('network');
    n.wifi_enabled.set(false);
    await settle();
    assert_eq(host.service_requests('network'), ['SetWifi(false)']);
    assert_eq(n.wifi_enabled.peek(), false);
});

test('the tooltip shows names as they are', async () => {
    host.fake_service('network', {
        ...SNAPSHOT,
        links: [
            { ...LINK, name: 'AT&T <5G>' },
            { id: '/AC/2', kind: 'vpn', name: 'R&D' },
        ],
        connectivity: 'portal',
    });
    await settle();
    assert_eq(summary(n), 'Wi-Fi · AT&T <5G> · signal 64% · VPN R&D · sign-in needed');
});

test('one VPN at a time: the others go off once the new one is up, not before', async () => {
    const vpn = (/** @type {string} */ id, active = false) => ({
        id,
        name: id,
        kind: 'vpn',
        active,
    });
    host.fake_service('network', {
        ...SNAPSHOT,
        connections: [vpn('u-a', true), vpn('u-b'), vpn('u-c')],
    });
    await settle();
    host.service_requests('network');
    const [a, b] = n.connections.peek();
    /** @type {string[]} */
    const marks = [];
    const mark = (/** @type {unknown} */ id, /** @type {boolean | null} */ on) =>
        marks.push(`${id}:${on === null ? 'done' : on ? 'on' : 'off'}`);
    await run_task(switch_vpn(n, b, true, true, mark), tasks);
    assert_eq(host.service_requests('network'), ['Activate("u-b")', 'DeactivateProfile("u-a")']);
    // b shows as coming on, then a as going off once b is up; each settles after.
    assert_eq(marks, ['u-b:on', 'u-b:done', 'u-a:off', 'u-a:done']);
    assert_eq([a.active.peek(), b.active.peek()], [false, true]);
    // Not exclusive: both stay.
    await run_task(switch_vpn(n, a, true, false), tasks);
    assert_eq(host.service_requests('network'), ['Activate("u-a")']);
    assert_eq([a.active.peek(), b.active.peek()], [true, true]);
});

test('a VPN that fails to come up leaves the active one', async () => {
    const vpn = (/** @type {string} */ id, active = false) => ({
        id,
        name: id,
        kind: 'vpn',
        active,
    });
    // The fake has no "u-gone" profile, so activating it fails as NetworkManager would.
    host.fake_service('network', { ...SNAPSHOT, connections: [vpn('u-a', true)] });
    await settle();
    host.service_requests('network');
    const [a] = n.connections.peek();
    const gone = {
        ...a,
        id: 'u-gone',
        activate: () => Promise.reject(new Error("network: activate: couldn't connect")),
    };
    /** @type {string[]} */
    const marks = [];
    const mark = (/** @type {unknown} */ id, /** @type {boolean | null} */ on) =>
        marks.push(`${id}:${on === null ? 'done' : on ? 'on' : 'off'}`);
    assert_eq(
        (await rejection(run_task(switch_vpn(n, gone, true, true, mark), tasks))).message,
        "network: activate: couldn't connect",
    );
    assert_eq([host.service_requests('network'), a.active.peek()], [[], true]);
    assert_eq(marks, ['u-gone:on', 'u-gone:done'], 'settled after the failure; a untouched');
});

test('a VPN swaps in the icon with the lock drawn in', () => {
    host.fake_service('network', SNAPSHOT);
    const wifi = n.primary.peek();
    assert_eq(link_icon(wifi, false, false), icon.wifi_strength_3);
    assert_eq(link_icon(wifi, false, true), icon.wifi_strength_3_lock);
    assert_eq(icon.wifi(5, { lock: true }), icon.wifi_strength_0_lock);
    const cable = { kind: { get: () => 'ethernet' } };
    assert_eq(link_icon(/** @type {any} */ (cable), false, true), icon.ethernet_lock);
});

test('rates read well, and failures carry a reason to show', async () => {
    assert_eq([12, 1234, 345_678, 1_200_000, null].map(format.rate), [
        '12 B/s',
        '1.2 KB/s',
        '346 KB/s',
        '1.2 MB/s',
        '',
    ]);
    const [, , neighbour] = n.networks.peek();
    const failed = /** @type {Error & { reason?: string }} a host error */ (
        await rejection(neighbour.join())
    );
    assert_eq(failed.reason, 'Needs a password');
});

test('networks list connected, then saved, then the rest, each by strength', () => {
    /**
     * @param {string} id
     * @param {number} strength
     * @param {boolean} [active]
     * @param {boolean} [known]
     */
    const wifi = (id, strength, active = false, known = false) => ({
        id,
        active: { get: () => active },
        known: { get: () => known },
        strength: { get: () => strength },
    });
    const networks = [
        wifi('open-weak', 20),
        wifi('saved-weak', 30, false, true),
        wifi('open-strong', 90),
        wifi('connected', 10, true, true),
        wifi('saved-strong', 70, false, true),
    ];
    // Plain stand-ins: `ordered` reads only these three fields.
    const ids = ordered(/** @type {any} */ (networks)).map((w) => w.id);
    assert_eq(ids, ['connected', 'saved-strong', 'saved-weak', 'open-strong', 'open-weak']);
});

await run();
