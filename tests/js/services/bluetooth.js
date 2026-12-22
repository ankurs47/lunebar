// svc.bluetooth (services.md) over a fake BlueZ: fields and live devices, the feed leased while
// read and the discovery hold while held, power and trust as writable fields, and the devices'
// async methods: they resolve when BlueZ confirms, reject with its reason, and reject with an
// AbortError when their owner goes.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, reading, rejection, run, settle, test, thrown } from '../harness.js';

const PODS = {
    id: '00:11:22:33:44:55',
    name: 'Pods',
    icon: 'audio-headset',
    paired: true,
    trusted: true,
    connected: true,
    battery: 80,
};
const MOUSE = { id: '00:11:22:33:44:66', name: 'MX Master', icon: 'input-mouse', paired: true };
const SPEAKER = { id: '00:11:22:33:44:77', name: 'Speaker', icon: 'audio-card' };
const SNAPSHOT = { powered: true, devices: [PODS, MOUSE, SPEAKER] };

host.fake_service('bluetooth', SNAPSHOT);
const { svc } = await import('lunebar');
const { current_owner, Owner } = await import('lunebar:/lunebar/reactive/owner.js');
const { device_icon, summary } = await import('lunebar:/builtins/bluetooth/shared.js');
host.service_configure('bluetooth', { linger: 0 });
const b = svc.bluetooth;

/** @typedef {import('lunebar:/lunebar/services/svc.js').BluetoothDevice} Device */

/** @param {string} id */
const device = (id) => {
    const found = /** @type {Device[]} */ (b.devices.peek()).find((d) => d.id === id);
    if (!found) throw new Error(`no device ${id}`);
    return found;
};

// First: a peek touches the feed for a few seconds.
test('the feed runs while read, discovery while held', async () => {
    assert_eq(host.service_following('bluetooth'), { devices: false, discovery: false });
    const stop = reading(() => b.devices.get());
    await settle();
    assert_eq(host.service_following('bluetooth'), { devices: true, discovery: false });
    const owner = new Owner(current_owner());
    owner.run(() => b.hold('discovery'));
    await settle();
    assert_eq(host.service_following('bluetooth'), { devices: true, discovery: true });
    owner.dispose();
    stop();
    await settle();
    assert_eq(host.service_following('bluetooth'), { devices: false, discovery: false });
    // @ts-expect-error: an intent it doesn't have, on purpose
    assert_eq(thrown(() => b.hold('live')).message, "svc.bluetooth.hold: one of 'discovery'");
});

test('devices are live items by address', () => {
    const ids = /** @type {Device[]} */ (b.devices.peek()).map((d) => d.id);
    assert_eq(ids, [PODS.id, MOUSE.id, SPEAKER.id]);
    const pods = device(PODS.id);
    assert_eq([pods.name.peek(), pods.battery.peek(), pods.connected.peek()], ['Pods', 80, true]);
    assert_eq(device(MOUSE.id).battery.peek(), null);
});

test('connecting, pairing and forgetting resolve when BlueZ confirms, or reject why', async () => {
    host.fake_service('bluetooth', SNAPSHOT);
    host.service_requests('bluetooth');
    const mouse = device(MOUSE.id);
    await mouse.connect_device();
    assert_eq(mouse.connected.peek(), true);
    await mouse.disconnect_device();
    const speaker = device(SPEAKER.id);
    await speaker.pair();
    assert_eq([speaker.paired.peek(), speaker.trusted.peek()], [true, true]);
    await speaker.forget();
    assert_eq(/** @type {Device[]} */ (b.devices.peek()).length, 2);
    host.fake_service('bluetooth', { ...SNAPSHOT, powered: false });
    await settle();
    const failed = await rejection(device(MOUSE.id).connect_device());
    assert_eq(failed.message, 'bluetooth: connect: Not Ready');
    assert_eq(host.service_requests('bluetooth'), [
        `Connect("${MOUSE.id}")`,
        `Disconnect("${MOUSE.id}")`,
        `Pair("${SPEAKER.id}")`,
        `Forget("${SPEAKER.id}")`,
        `Connect("${MOUSE.id}")`,
    ]);
});

test('an async call rejects with an AbortError when its owner goes first', async () => {
    host.fake_service('bluetooth', SNAPSHOT);
    await settle();
    const owner = new Owner(current_owner());
    const call = owner.run(() => device(MOUSE.id).connect_device());
    owner.dispose();
    assert_eq((await rejection(call)).name, 'AbortError');
});

test('power and trust are writable fields', async () => {
    host.fake_service('bluetooth', SNAPSHOT);
    await settle();
    host.service_requests('bluetooth');
    b.powered.set(false);
    device(MOUSE.id).trusted.set(true);
    await settle();
    assert_eq(host.service_requests('bluetooth'), [
        'SetPowered(false)',
        `SetTrusted("${MOUSE.id}", true)`,
    ]);
    assert_eq([b.powered.peek(), device(MOUSE.id).trusted.peek()], [false, true]);
});

test('without an adapter, unavailable and empty', async () => {
    host.fake_service('bluetooth', { available: false, powered: false, devices: [] });
    await settle();
    assert_eq([b.available.peek(), b.devices.peek()], [false, []]);
    host.fake_service('bluetooth', SNAPSHOT);
});

test('the summary and icons', async () => {
    host.fake_service('bluetooth', SNAPSHOT);
    await settle();
    assert_eq(summary(b), 'Pods · 80%');
    host.fake_service('bluetooth', { ...SNAPSHOT, devices: [PODS, { ...MOUSE, connected: true }] });
    await settle();
    assert_eq(summary(b), '2 devices connected: Pods, MX Master');
    host.fake_service('bluetooth', { ...SNAPSHOT, devices: [MOUSE] });
    await settle();
    assert_eq(summary(b), 'No devices connected');
    host.fake_service('bluetooth', { ...SNAPSHOT, powered: false });
    await settle();
    assert_eq(summary(b), 'Bluetooth off');
    const icon_of = (/** @type {string | null} */ name) =>
        /** @type {{ value: unknown }} */ (
            device_icon(/** @type {never} a fake with only icon */ ({ icon: { get: () => name } }))
        ).value;
    assert_eq(
        [icon_of('input-mouse'), icon_of('camera-photo'), icon_of(null)],
        ['mouse', 'bluetooth', 'bluetooth'],
    );
});

await run();
