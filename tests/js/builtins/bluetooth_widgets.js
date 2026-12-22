// w.bluetooth and its dropdown (builtins.md) over a fake BlueZ: the icon, the count and states as
// classes, hidden without an adapter or (`when_off: 'hide'`) while off, and the dropdown's devices, the search that scans while it shows, and clicks that connect
// and pair. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, settle, test } from '../harness.js';

needs_display();

const PODS = {
    id: '00:11:22:33:44:55',
    name: 'Pods',
    icon: 'audio-headset',
    paired: true,
    connected: true,
    battery: 80,
};
const MOUSE = { id: '00:11:22:33:44:66', name: 'MX Master', icon: 'input-mouse', paired: true };
const SPEAKER = { id: '00:11:22:33:44:77', name: 'Speaker', icon: 'audio-card' };
const BASE = { powered: true, devices: [PODS, MOUSE, SPEAKER] };

/** @param {Record<string, unknown>} [changes] */
const send = (changes = {}) => host.fake_service('bluetooth', { ...BASE, ...changes });

send();
const { dropdowns, state, w } = await import('lunebar');
const { assert_frees, has, on_bar, opened, texts, with_class } = await import('../tree.js');

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */

/** @param {Tree} t */
const click = (t) => host.emit(/** @type {number} a widget JS made */ (t.id), 'clicked', null);

// First, before other tests' widgets hold the feed.
test('the bar runs the feed; only a search holds discovery', async () => {
    host.service_configure('bluetooth', { linger: 0 });
    on_bar(w.bluetooth({ name: 'feeds' }));
    await settle();
    assert_eq(host.service_following('bluetooth'), { devices: true, discovery: false });
    const open = opened(() => dropdowns.bluetooth());
    await settle();
    assert_eq(host.service_following('bluetooth').discovery, false, 'opening alone scans nothing');
    click(with_class(open.tree(), 'search')[0]);
    await settle();
    assert_eq(host.service_following('bluetooth').discovery, true, 'searching');
    open.dispose();
    await settle();
    assert_eq(host.service_following('bluetooth'), { devices: true, discovery: false });
});

test('the icon, the count past one, and states as classes', async () => {
    send();
    await settle();
    const widget = on_bar(w.bluetooth({ name: 'a' }));
    assert_eq(
        [widget().visible, has(widget(), 'connected'), has(widget(), 'off')],
        [true, true, false],
    );
    assert_eq(with_class(widget(), 'count')[0].visible, false, 'one device: no count');
    send({ devices: [PODS, { ...MOUSE, connected: true }] });
    await settle();
    const [count] = with_class(widget(), 'count');
    assert_eq([count.visible, count.text], [true, '2']);
    assert_eq(
        widget().tooltip,
        '2 devices connected: Pods, MX Master\nClick to see the devices · middle-click to turn Bluetooth on or off',
    );
    send({ powered: false });
    await settle();
    assert_eq([has(widget(), 'off'), has(widget(), 'emphasis-muted')], [true, true]);
    send({ available: false, powered: false, devices: [] });
    await settle();
    assert_eq(widget().visible, false, 'no adapter');
});

test("when_off: 'hide' hides it while off; count: false never counts", async () => {
    send({ powered: false });
    await settle();
    const widget = on_bar(w.bluetooth({ name: 'b', when_off: 'hide', count: false }));
    assert_eq(widget().visible, false);
    send({ devices: [PODS, { ...MOUSE, connected: true }] });
    await settle();
    assert_eq([widget().visible, with_class(widget(), 'count').length], [true, 0]);
});

test('the dropdown: header, known devices, the search, settings', async () => {
    send();
    await settle();
    const open = opened(() => dropdowns.bluetooth());
    const { tree } = open;
    const section = (/** @type {string} */ c) => texts(with_class(tree(), c)[0]);
    assert_eq(texts(with_class(tree(), 'header')[0]), ['1 connected']);
    assert_eq(section('bluetooth_devices'), ['Devices', 'Pods', 'Connected', '80%', 'MX Master']);
    assert_eq(section('bluetooth_nearby'), ['Nearby', 'Search for devices']);
    assert_eq(texts(with_class(tree(), 'manager')[0]), ['Bluetooth settings']);
    click(with_class(tree(), 'search')[0]);
    await settle();
    assert_eq(section('bluetooth_nearby'), ['Nearby', 'Speaker']);
    send({ devices: [PODS, MOUSE] });
    await settle();
    assert_eq(section('bluetooth_nearby'), ['Nearby', 'Searching…']);
    send({ powered: false });
    await settle();
    assert_eq(texts(with_class(tree(), 'header')[0]), ['Bluetooth off']);
    const [empty] = with_class(tree(), 'empty');
    assert_eq([empty.visible, texts(empty)[0]], [true, 'Bluetooth is off']);
    open.dispose();
});

test('a click connects or disconnects a device, and pairs one nearby', async () => {
    send();
    await settle();
    host.service_requests('bluetooth');
    const open = opened(() => dropdowns.bluetooth({ manager: null }));
    /** @param {string} name */
    const row = (name) => {
        const found = with_class(open.tree(), 'device').find((r) => texts(r).includes(name));
        if (!found) throw new Error(`no row for ${name}`);
        return found;
    };
    click(row('MX Master').children[0]);
    await settle();
    click(row('Pods').children[0]);
    await settle();
    click(with_class(open.tree(), 'search')[0]);
    await settle();
    click(row('Speaker').children[0]);
    await settle();
    assert_eq(host.service_requests('bluetooth'), [
        `Connect("${MOUSE.id}")`,
        `Disconnect("${PODS.id}")`,
        `Pair("${SPEAKER.id}")`,
        `Connect("${SPEAKER.id}")`,
    ]);
    assert_eq(with_class(open.tree(), 'manager').length, 0, 'manager: null drops the button');
    open.dispose();
});

test('a failure shows its reason under the row', async () => {
    const refused = Object.assign(new Error('bluetooth: connect: Page Timeout'), {
        reason: 'Page Timeout',
    });
    const mouse = {
        id: MOUSE.id,
        name: state('MX Master'),
        icon: state('input-mouse'),
        paired: state(true),
        trusted: state(true),
        connected: state(false),
        busy: state(false),
        battery: state(null),
        connect_device: () => Promise.reject(refused),
        forget: () => Promise.resolve(),
    };
    const source = { available: state(true), powered: state(true), devices: state([mouse]) };
    const open = opened(() =>
        dropdowns.bluetooth_devices({ source: /** @type {never} a plain fake */ (source) }),
    );
    click(with_class(open.tree(), 'device')[0].children[0]);
    await settle();
    assert_eq(texts(with_class(open.tree(), 'device')[0]).includes('Page Timeout'), true);
    open.dispose();
});

test('a pairing connects after its row leaves Nearby', async () => {
    // BlueZ says Paired before Pair returns: the row goes, and the pairing must go on.
    /** @type {() => void} */
    let paired = () => {};
    let connects = 0;
    const paired_flag = state(false);
    const speaker = {
        id: SPEAKER.id,
        name: state('Speaker'),
        icon: state(null),
        paired: paired_flag,
        trusted: state(false),
        connected: state(false),
        busy: state(false),
        battery: state(null),
        pair: () => {
            paired_flag.set(true);
            return new Promise((resolve) => {
                paired = () => resolve(undefined);
            });
        },
        connect_device: () => {
            connects += 1;
            return Promise.resolve();
        },
    };
    const source = { available: state(true), powered: state(true), devices: state([speaker]) };
    const open = opened(() =>
        dropdowns.bluetooth_nearby({ source: /** @type {never} a plain fake */ (source) }),
    );
    click(with_class(open.tree(), 'search')[0]);
    await settle();
    click(with_class(open.tree(), 'device')[0].children[0]);
    await settle();
    assert_eq(with_class(open.tree(), 'device').length, 0, 'gone from Nearby');
    paired();
    await settle();
    assert_eq(connects, 1);
    open.dispose();
});

test('freeing frees the widget and the dropdown', async () => {
    send();
    await settle();
    await assert_frees(() => w.bluetooth({ name: 'freed' }));
    await assert_frees(() => dropdowns.bluetooth());
});

await run();
