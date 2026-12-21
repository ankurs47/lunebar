// svc.audio (services.md) over the fake audio server: fields and live items, feeds leased while
// read and released after, writable fields that move when the server confirms, and the methods.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, present, reading, run, settle, test, thrown } from '../harness.js';

/**
 * @param {string} id
 * @param {number} volume
 * @param {Record<string, unknown>} [fields]
 */
const dev = (id, volume, fields = {}) => ({ id, name: id.toUpperCase(), volume, ...fields });

const SNAPSHOT = {
    available: true,
    default_sink: 'speakers',
    default_source: 'mic',
    sinks: [
        dev('headphones', 30),
        dev('speakers', 40, {
            ports: [
                { id: 'analog', name: 'Analog', available: true },
                { id: 'hdmi', name: 'HDMI', available: false },
            ],
            port: 'analog',
        }),
    ],
    sources: [dev('mic', 70)],
    streams: [
        { id: 5, app: 'Firefox', app_id: 'firefox', title: 'Song', volume: 80, device: 'speakers' },
    ],
    recordings: [],
};

host.fake_service('audio', SNAPSHOT);
const { svc } = await import('lunebar');
const { stepped } = await import('lunebar:/lunebar/widgets/controls/meter.js');
const audio = svc.audio;
// Feeds stop as soon as nothing reads them, so the tests see each release.
host.service_configure('audio', { linger: 0 });

test('fields are signals and devices are live items', () => {
    assert_eq(
        [audio.available.peek(), audio.volume.peek(), audio.mic_volume.peek()],
        [true, 40, 70],
    );
    const [headphones, speakers] = audio.sinks.peek();
    assert_eq(
        [headphones.id, headphones.name.peek(), headphones.default.peek()],
        ['headphones', 'HEADPHONES', false],
    );
    assert_eq(audio.sink.peek(), speakers);
    assert_eq(speakers.ports.peek().length, 2);
    assert_eq(audio.max_volume.peek(), 100);
});

// The streams feed: the devices one was touched by the reads above, which keep it a while.
test('reading a field leases its feed until nothing reads it', async () => {
    assert_eq(host.service_following('audio').streams, false);
    const stop = reading(() =>
        audio.streams
            .get()
            .map((/** @type {import('lunebar:/lunebar/services/svc.js').AudioStream} */ s) =>
                s.volume.get(),
            ),
    );
    const also = reading(() => audio.recordings.get());
    await settle();
    assert_eq(host.service_following('audio').streams, true);
    stop();
    await settle();
    assert_eq(host.service_following('audio').streams, true, 'still read');
    also();
    await settle();
    assert_eq(host.service_following('audio').streams, false);
});

test('a write is sent and the field moves when the server confirms', async () => {
    host.service_requests('audio');
    audio.volume.set(55);
    present(audio.sink.peek()).port.set('hdmi');
    audio.streams.peek()[0].muted.set(true);
    assert_eq(host.service_requests('audio'), [
        'Volume(Sink("speakers"), 55.0)',
        'Port(Sink("speakers"), "hdmi")',
        'Mute(Stream(5), true)',
    ]);
    await settle();
    assert_eq(audio.volume.peek(), 55);
    assert_eq(present(audio.sink.peek()).port.peek(), 'hdmi');
    assert_eq(audio.streams.peek()[0].muted.peek(), true);
});

test('toggle and update ask the server too', async () => {
    await settle();
    host.service_requests('audio');
    const [muted, volume] = [audio.muted.peek(), present(audio.volume.peek())];
    audio.muted.toggle();
    audio.volume.update((v) => present(v) - 5);
    assert_eq(host.service_requests('audio'), [
        `Mute(Sink("speakers"), ${!muted})`,
        `Volume(Sink("speakers"), ${(volume - 5).toFixed(1)})`,
    ]);
});

test('writes are clamped to max_volume and bad ones throw', () => {
    host.service_requests('audio');
    audio.mic_volume.set(400);
    assert_eq(host.service_requests('audio'), ['Volume(Source("mic"), 100.0)']);
    // @ts-expect-error: a bad level, on purpose
    const { message } = thrown(() => audio.volume.set('loud'));
    assert_eq(message.includes('a level'), true, message);
});

test('make_default and move_to', async () => {
    host.service_requests('audio');
    const [headphones] = audio.sinks.peek();
    headphones.make_default();
    audio.streams.peek()[0].move_to('headphones');
    assert_eq(host.service_requests('audio'), [
        'MakeDefault(Sink("headphones"))',
        'Move(Stream(5), "headphones")',
    ]);
    await settle();
    assert_eq(audio.sink.peek(), headphones);
    assert_eq(audio.volume.peek(), 30);
    assert_eq(audio.streams.peek()[0].device.peek(), 'headphones');
});

test('service options are checked', () => {
    const { message } = thrown(() => host.service_configure('audio', { max_volum: 150 }));
    assert_eq(message, 'services.audio.max_volum: unknown option; options: linger, max_volume');
});

test('scroll steps land on the step grid, within the maximum', () => {
    assert_eq([stepped(47, 'up', 5, 100), stepped(47, 'down', 5, 100)], [50, 45]);
    assert_eq([stepped(50, 'up', 5, 100), stepped(50, 'left', 5, 100)], [55, 45]);
    assert_eq([stepped(98, 'up', 5, 100), stepped(2, 'down', 5, 100)], [100, 0]);
    assert_eq([stepped(100, 'up', 5, 150), stepped(null, 'up', 5, 100)], [105, null]);
});

await run();
