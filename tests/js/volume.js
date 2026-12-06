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
const { bar_specs, build_content } = await import('lunebar:/lunebar/bars.js');
const { mixer } = await import('lunebar:/lunebar/builtins/mixer.js');
const { build, Mount } = await import('lunebar:/lunebar/widgets/mount.js');
const { current_owner, Owner } = await import('lunebar:/lunebar/owner.js');

/** @typedef {{ type: string, classes: string[], visible: boolean, text: string | null, children: Tree[] }} Tree */

const output = { connector: 'DP-1', make: '', model: '', description: '' };

/**
 * The bar's centre section's first widget, as a tree, re-read on each call.
 *
 * @param {import('lunebar:/lunebar/widgets/blueprint.js').Blueprint} widget
 */
function on_bar(widget) {
    const [spec] = bar_specs({ main: { center: [widget] } });
    const { widget: content } = build_content(spec, output);
    return () => /** @type {Tree} */ (host.inspect(content.id)).children[1].children[0];
}

/**
 * The mixer, built on its own as its dropdown builds it.
 *
 * @param {import('lunebar:/lunebar/builtins/mixer.js').MixerOptions} [options]
 */
function opened(options) {
    const owner = new Owner(current_owner());
    const content = owner.run(() => mixer(options));
    const widget = build(content, new Mount({ output, bar: 'main', owner }));
    return () => /** @type {Tree} */ (host.inspect(widget.id));
}

/** The text of every shown, non-empty label under `t`. @param {Tree} t @returns {string[]} */
const texts = (t) => (t.visible ? [...(t.text ? [t.text] : []), ...t.children.flatMap(texts)] : []);

/** @param {Tree} t @param {string} c */
const has = (t, c) => t.classes.includes(c);

/** Every node under `t` with class `c`. @param {Tree} t @param {string} c @returns {Tree[]} */
const with_class = (t, c) => [
    ...(has(t, c) ? [t] : []),
    ...t.children.flatMap((x) => with_class(x, c)),
];

// First: the bars the later tests build keep reading the streams.
test('mic: false never runs the streams feed; the open mixer does, until it closes', async () => {
    host.service_configure('audio', { linger: 0 });
    send();
    await settle();
    on_bar(w.volume({ mic: false, name: 'e' }));
    await settle();
    assert_eq(host.audio_following(), { devices: true, streams: false });
    const owner = new Owner(current_owner());
    build(owner.run(mixer), new Mount({ output, bar: 'main', owner }));
    assert_eq(host.audio_following().streams, true);
    owner.dispose();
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
    const view = opened();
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
    const view = opened();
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
        mic_volume: state(Number.NaN),
        mic_muted: state(false),
        streams: state([]),
    };
    const [row] = with_class(opened({ source })(), 'output');
    assert_eq(texts(row).includes('Custom out'), true);
});

await run();
