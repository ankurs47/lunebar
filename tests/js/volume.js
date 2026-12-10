// w.volume and its mixer (builtins.md) over the fake audio server: the parts and their classes, the
// mic shown while an app records, hidden while the server doesn't answer, and the mixer's
// sections. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test } from './harness.js';

needs_display();

/**
 * @param {string} id
 * @param {number} volume
 * @param {Record<string, unknown>} [fields]
 */
const dev = (id, volume, fields = {}) => ({ id, name: id.toUpperCase(), volume, ...fields });

const PORTS = [
    { id: 'speaker', name: 'Speaker', available: true },
    { id: 'headphones', name: 'Headphones', available: true },
];
const BASE = {
    available: true,
    default_sink: 'speakers',
    default_source: 'mic',
    sinks: [dev('speakers', 40, { ports: PORTS, port: 'speaker' })],
    sources: [dev('mic', 70, { muted: true })],
    streams: [{ id: 5, app: 'Firefox', app_id: 'firefox', title: 'Song', volume: 80 }],
    recordings: [],
};

/** @param {Record<string, unknown>} [changes] */
const send = (changes = {}) => host.fake_audio({ ...BASE, ...changes });

send();
const { state, w } = await import('lunebar');
const { mixer } = await import('lunebar:/lunebar/builtins/mixer.js');
const { assert_frees, has, on_bar, opened, texts, with_class } = await import('./tree.js');

/**
 * The mixer, built on its own as its dropdown builds it; its tree, re-read on each call.
 *
 * @param {import('lunebar:/lunebar/builtins/mixer.js').MixerOptions} [options]
 */
const mixer_tree = (options) => opened(() => mixer(options)).tree;

// First: the bars the later tests build keep reading the streams.
test('mic: false never runs the streams feed; the open mixer does, until it closes', async () => {
    host.service_configure('audio', { linger: 0 });
    send();
    await settle();
    on_bar(w.volume({ mic: false, name: 'e' }));
    await settle();
    assert_eq(host.audio_following(), { devices: true, streams: false });
    const open = opened(() => mixer());
    assert_eq(host.audio_following().streams, true);
    open.dispose();
    await settle();
    assert_eq(host.audio_following().streams, false);
});

test('the output level, its states as classes; the mic only while an app records', async () => {
    send();
    await settle();
    const widget = on_bar(w.volume());
    assert_eq(
        [has(widget(), 'volume'), has(widget(), 'mic_muted'), has(widget(), 'muted')],
        [true, true, false],
    );
    assert_eq(texts(widget()), ['40%']);
    send({ recordings: [{ id: 9, app: 'OBS', volume: 100 }] });
    await settle();
    assert_eq(texts(widget()), ['40%', '70%']);
    assert_eq(has(widget(), 'recording'), true);
});

test('mic: true shows it always; percent: false drops the numbers', async () => {
    send();
    await settle();
    // Named apart: two widgets of one name on a bar can't both have dropdowns.
    assert_eq(texts(on_bar(w.volume({ mic: true, name: 'a' }))()), ['40%', '70%']);
    assert_eq(texts(on_bar(w.volume({ percent: false, mic: true, name: 'b' }))()), []);
    assert_eq(with_class(on_bar(w.volume({ mic: false, name: 'c' }))(), 'mic').length, 0);
});

test('hidden while the audio server does not answer', async () => {
    send({ available: false });
    await settle();
    const widget = on_bar(w.volume({ name: 'd' }));
    assert_eq(widget().visible, false);
    send();
    await settle();
    assert_eq(widget().visible, true);
});

test('the mixer: the output, and in its details the ports, input, and the apps', async () => {
    send();
    await settle();
    const view = mixer_tree();
    const shown = texts(view());
    for (const t of ['SPEAKERS', 'Play on', 'Speaker', 'Headphones', 'Input', 'Firefox', 'Song']) {
        assert_eq(shown.includes(t), true, `'${t}' in ${JSON.stringify(shown)}`);
    }
    const ports = with_class(view(), 'port');
    assert_eq([has(ports[0], 'active'), has(ports[1], 'active')], [true, false]);
    assert_eq(with_class(view(), 'stream').length, 1);
    send({ streams: [] });
    await settle();
    assert_eq(texts(view()).includes('Applications'), false);
});

test('the output row shows the short name, the details the full one', async () => {
    send({ sinks: [dev('speakers', 40, { short_name: 'Desk', ports: PORTS })] });
    await settle();
    const view = mixer_tree();
    const [output] = with_class(view(), 'output');
    assert_eq(texts(output).includes('Desk'), true);
    assert_eq(texts(output).includes('SPEAKERS'), false);
    const [device] = with_class(view(), 'device');
    assert_eq(texts(device), ['SPEAKERS']);
});

test('a custom source without short names shows the device name', () => {
    const sink = {
        id: 'out',
        name: state('Custom out'),
        volume: state(30),
        muted: state(false),
        default: state(true),
        ports: state([]),
        port: state(null),
        make_default() {},
    };
    const source = {
        sinks: state([sink]),
        sources: state([]),
        sink: state(sink),
        source: state(null),
        volume: state(30),
        muted: state(false),
        mic_volume: state(null),
        mic_muted: state(false),
        streams: state([]),
    };
    const [row] = with_class(mixer_tree({ source })(), 'output');
    assert_eq(texts(row).includes('Custom out'), true);
});

/**
 * The `bar.icon` names of the embedded icons shown under `t`, in order.
 *
 * @param {import('./tree.js').Tree} t
 * @returns {string[]}
 */
const icons = (t) => {
    if (!t.visible) return [];
    const shown = t.type === 'GtkImage' && t.id !== null ? host.icon_shown(t.id)?.value : null;
    const own = shown?.match(/^lunebar-(.+)-symbolic$/)?.[1];
    return [...(own ? [own] : []), ...t.children.flatMap(icons)];
};

/** @param {Record<string, unknown>} fields the sink's */
const send_sink = (fields) => send({ sinks: [dev('speakers', 40, fields)] });

test('the output shows its kind: icon name, else form factor, else the port type', async () => {
    const widget = on_bar(w.volume({ name: 'f' }));
    for (const [fields, want] of /** @type {[Record<string, unknown>, string][]} */ ([
        [{ icon: 'audio-headphones-bluetooth' }, 'headphones'],
        [{ icon: 'audio-card-analog-pci', form_factor: 'headset' }, 'headset'],
        [{ ports: [{ ...PORTS[0], kind: 'hdmi' }], port: 'speaker' }, 'tv'],
        [{ icon: 'audio-card-analog-pci', ports: PORTS, port: 'speaker' }, 'volume_medium'],
        [{ icon: 'audio-speakers', muted: true }, 'volume_muted'],
    ])) {
        send_sink(fields);
        await settle();
        assert_eq(icons(widget()), [want], JSON.stringify(fields));
    }
});

test("device_icon: 'beside' adds the kind before the level; false never shows it", async () => {
    send_sink({ icon: 'audio-headphones' });
    await settle();
    const beside = on_bar(w.volume({ device_icon: 'beside', name: 'g' }));
    assert_eq(icons(beside()), ['headphones', 'volume_medium']);
    assert_eq(with_class(beside(), 'device').length, 1);
    assert_eq(icons(on_bar(w.volume({ device_icon: false, name: 'h' }))()), ['volume_medium']);
    send_sink({});
    await settle();
    assert_eq(icons(beside()), ['volume_medium'], 'unknown: no kind shown');
});

test("the mixer's output row and device rows show the kinds", async () => {
    send({
        sinks: [
            dev('hdmi', 40, { form_factor: 'tv' }),
            dev('speakers', 40, { icon: 'audio-speakers' }),
        ],
        default_sink: 'speakers',
    });
    await settle();
    const view = mixer_tree();
    assert_eq(icons(with_class(view(), 'mute')[0]), ['speaker']);
    const kinds = with_class(view(), 'kind').flatMap(icons);
    assert_eq(kinds, ['tv', 'speaker']);
    const plain = mixer_tree({ device_icon: false });
    assert_eq(icons(with_class(plain(), 'mute')[0]), ['volume_medium']);
    assert_eq(with_class(plain(), 'kind').length, 0);
});

test('freeing the volume and the mixer frees what they made', async () => {
    send();
    await settle();
    await assert_frees(() => w.volume({ mic: true }));
    await assert_frees(() => w.volume({ device_icon: 'beside', name: 'i' }));
    await assert_frees(() => mixer());
});

await run();
