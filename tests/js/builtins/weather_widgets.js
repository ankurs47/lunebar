// w.weather's dropdown (builtins.md) over the test server: the refresh button
// shows only while the last update failed, and a click fetches again. Needs a display, so it
// skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, test, until } from '../harness.js';

needs_display();

host.fake_service('location', { latitude: 52.52, longitude: 13.41, source: 'time_zone' });
const bar = await import('lunebar');
const { read } = bar;
// The weather's three modules, as one namespace.
const wx = {
    ...(await import('lunebar:/builtins/weather/data.js')),
    ...(await import('lunebar:/builtins/weather/forecast.js')),
    ...(await import('lunebar:/builtins/weather/weather.js')),
};
const { has, on_bar, opened, texts, with_class } = await import('../tree.js');
host.service_configure('location', { linger: 0 });

const base = host.http_server();
const forecast_reply = /** @type {string} */ (
    await read('../fixtures/weather/forecast_berlin.json')
);
const hits = () => host.http_hits().filter((h) => h.path === '/forecast').length;

test('the refresh button: hidden while updates work, shown after a failure, and it refetches', async () => {
    host.http_route('/forecast', { body: forecast_reply });
    const w = wx.forecast({
        location: { latitude: 52.52, longitude: 13.41, name: 'Berlin' },
        units: 'metric',
        api: { forecast: `${base}/forecast` },
    });
    const open = opened(() => wx.forecast_view(w));
    const button = () => with_class(open.tree(), 'refresh')[0];
    await until(() => !w.forecast.pending.peek());
    assert_eq(button().visible, false, 'hidden while updates work');
    host.http_route('/forecast', { status: 500, body: 'down' });
    w.forecast.refresh();
    await until(() => button().visible);
    const before = hits();
    host.http_route('/forecast', { body: forecast_reply });
    host.emit(/** @type {number} a widget JS made */ (button().id), 'clicked', null);
    await until(() => !button().visible);
    assert_eq(hits(), before + 1, 'the click fetched again');
    open.dispose();
});

test('the header shows the condition icon beside the place once the forecast is in', async () => {
    host.http_route('/forecast', { body: forecast_reply });
    const w = wx.forecast({
        location: { latitude: 52.52, longitude: 13.41, name: 'Berlin' },
        units: 'metric',
        api: { forecast: `${base}/forecast` },
    });
    const open = opened(() => wx.forecast_view(w));
    const header = () => with_class(open.tree(), 'header')[0];
    const icons = () => with_class(header(), 'icon').filter((i) => i.visible);
    assert_eq(icons().length, 0, 'no icon slot before the forecast is in');
    await until(() => !w.forecast.pending.peek());
    assert_eq(texts(header()).includes('Berlin'), true, 'the place');
    assert_eq(icons().length, 1, 'the condition icon');
    open.dispose();
});

test('the details tiles center their icon, value and caption alike', async () => {
    host.http_route('/forecast', { body: forecast_reply });
    const w = wx.forecast({
        location: { latitude: 52.52, longitude: 13.41, name: 'Berlin' },
        units: 'metric',
        api: { forecast: `${base}/forecast` },
    });
    const open = opened(() => wx.forecast_view(w));
    await until(() => !w.forecast.pending.peek());
    const tile = with_class(open.tree(), 'surface-panel').find((t) =>
        texts(t).includes('Humidity'),
    );
    /** @param {import('lunebar:/lunebar/generated/host_functions.js').Inspected} t @returns {number[]} */
    const aligns = (t) => [...(t.xalign === null ? [] : [t.xalign]), ...t.children.flatMap(aligns)];
    assert_eq(tile && aligns(tile), [0.5, 0.5]);
    open.dispose();
});

test('the dropdown: gusts in their unit, 24-hour times', async () => {
    host.http_route('/forecast', { body: forecast_reply });
    const w = wx.forecast({
        location: { latitude: 52.52, longitude: 13.41, name: 'Berlin' },
        units: 'metric',
        api: { forecast: `${base}/forecast` },
    });
    const open = opened(() => wx.forecast_view(w));
    await until(() => !w.forecast.pending.peek());
    const shown = texts(open.tree());
    assert_eq(
        shown.some((t) => /^Gusts \d+ km\/h$/.test(t)),
        true,
        shown.join(' | '),
    );
    assert_eq(
        shown.some((t) => /[AP]M$|\d(am|pm)$/.test(t)),
        false,
        'no 12-hour time, as the calendar',
    );
    open.dispose();
});

test('w.weather on a bar: the temperature, a condition class, and hidden without a location', async () => {
    host.http_route('/forecast', { body: forecast_reply });
    const api = { forecast: `${base}/forecast` };
    const pinned = on_bar(
        bar.w.weather({ location: { latitude: 52.52, longitude: 13.41 }, units: 'metric', api }),
    );
    await until(() => texts(pinned()).includes('8°C'));
    assert_eq(
        [has(pinned(), 'weather'), has(pinned(), 'rain'), pinned().visible],
        [true, true, true],
    );
    host.fake_service('location', null);
    const automatic = on_bar(bar.w.weather({ name: 'nowhere', units: 'metric', api }));
    await until(() => automatic().visible === false);
});

test('w.weather that never loaded: its tooltip says so, why, and how to retry', async () => {
    host.http_route('/forecast', { status: 500, body: 'down' });
    const api = { forecast: `${base}/forecast` };
    const location = { latitude: 48.14, longitude: 11.58 };
    const failed = on_bar(bar.w.weather({ name: 'failed', location, units: 'metric', api }));
    await until(() => texts(failed()).includes('—'));
    const lines = (failed().tooltip ?? '').split('\n');
    assert_eq(lines.slice(0, 2), [
        "The weather couldn't be loaded",
        'Click to open the forecast and try again',
    ]);
    assert_eq(lines[2]?.startsWith('Update failed'), true, lines.join(' / '));
    host.http_route('/forecast', { body: forecast_reply });
});

await run();
