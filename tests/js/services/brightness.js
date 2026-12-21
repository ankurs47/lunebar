// svc.brightness (services.md) over fake displays: the fields, writes to the first display and to
// an item, the `levels` feed while read, `hold('live')` until its owner goes, and the widget's
// choice of display.
import { host } from 'lunebar:/lunebar/core/host.js';
import { Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { assert_eq, reading, run, settle, test, thrown } from '../harness.js';

const DISPLAYS = [
    {
        id: 'backlight:intel',
        name: 'Built-in display',
        kind: 'backlight',
        level: 40,
        output: 'eDP-1',
    },
    { id: 'ddc:6', name: 'DELL U2723QE', kind: 'ddc', level: 70, output: 'DP-1' },
];

host.fake_service('brightness', { displays: DISPLAYS });
const { svc } = await import('lunebar');
const { pick } = await import('lunebar:/builtins/brightness.js');
host.service_configure('brightness', { linger: 0 });

// First: a peek touches the feed for a few seconds.
test('the levels feed runs while read', async () => {
    assert_eq(host.service_following('brightness'), { levels: false, live: false });
    /** @type {unknown} */
    let level = null;
    const stop = reading(() => {
        level = svc.brightness.level.get();
    });
    await settle();
    assert_eq([host.service_following('brightness').levels, level], [true, 40]);
    stop();
    await settle();
    assert_eq(host.service_following('brightness').levels, false);
});

test('a live hold follows fast until its owner goes', async () => {
    const owner = new Owner(null);
    owner.run(() => svc.brightness.hold('live'));
    assert_eq(host.service_following('brightness'), { levels: true, live: true });
    owner.dispose();
    await settle();
    assert_eq(host.service_following('brightness'), { levels: false, live: false });
    // @ts-expect-error: an intent the service doesn't have, as config code might pass.
    const { message } = thrown(() => svc.brightness.hold('fast'));
    assert_eq(message, "svc.brightness.hold: one of 'live'");
});

// Real backlights are read as the feed starts, so the first snapshot comes during the host call
// that starts it: it must not land inside the reader that called. Before any peek or write, which
// touch the feed for seconds: this needs it stopped.
test('a feed that publishes as it starts reaches its tracked reader', async () => {
    assert_eq(host.service_following('brightness').levels, false);
    host.fake_service(
        'brightness',
        { displays: [{ ...DISPLAYS[0], level: 55 }] },
        { on_follow: true },
    );
    /** @type {unknown} */
    let level = null;
    const stop = reading(() => {
        level = svc.brightness.level.get();
    });
    await settle();
    assert_eq(level, 55);
    stop();
    host.fake_service('brightness', { displays: DISPLAYS });
    await settle();
});

test('a reader gone before the lease is taken leaves no lease', async () => {
    const before = host.handle_counts();
    const stop = reading(() => svc.brightness.level.get());
    stop();
    await settle();
    assert_eq(host.handle_counts(), before);
    assert_eq(host.service_following('brightness').levels, false);
});

test('the first display is the level; every display is listed', () => {
    const b = svc.brightness;
    assert_eq([b.available.peek(), b.level.peek()], [true, 40]);
    const shown = b.displays
        .peek()
        .map((/** @type {import('lunebar:/lunebar/services/svc.js').BrightnessDisplay} */ d) => [
            d.id,
            d.kind.peek(),
            d.level.peek(),
            d.output.peek(),
        ]);
    assert_eq(shown, [
        ['backlight:intel', 'backlight', 40, 'eDP-1'],
        ['ddc:6', 'ddc', 70, 'DP-1'],
    ]);
});

test('levels are written to their display and move when confirmed', async () => {
    host.fake_service('brightness', { displays: DISPLAYS });
    host.service_requests('brightness');
    svc.brightness.level.set(55);
    svc.brightness.displays.peek()[1].level.set(0);
    assert_eq(host.service_requests('brightness'), [
        ['backlight:intel', 55],
        ['ddc:6', 1],
    ]);
    await settle();
    assert_eq(
        [svc.brightness.level.peek(), svc.brightness.displays.peek()[1].level.peek()],
        [55, 1],
    );
});

test('no displays: unavailable and neutral', async () => {
    host.fake_service('brightness', { displays: [] });
    await settle();
    assert_eq([svc.brightness.available.peek(), svc.brightness.level.peek()], [false, null]);
    host.fake_service('brightness', { displays: DISPLAYS });
});

test("the widget's display: its own output's, the first, or by id", async () => {
    host.fake_service('brightness', { displays: DISPLAYS });
    await settle();
    const all = svc.brightness.displays.peek();
    const id = (/** @type {{ id: string } | null} */ d) => d?.id ?? null;
    assert_eq(id(pick(all, 'own', 'DP-1')), 'ddc:6');
    assert_eq(id(pick(all, 'own', 'HDMI-A-1')), 'backlight:intel', 'none on it: the first');
    assert_eq(id(pick(all, 'primary', 'DP-1')), 'backlight:intel');
    assert_eq(id(pick(all, 'ddc:6', null)), 'ddc:6');
    assert_eq(id(pick(all, 'ddc:9', null)), null);
    assert_eq(pick([], 'own', 'DP-1'), null);
});

await run();
