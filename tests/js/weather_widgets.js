// The weather example's dropdown (examples/weather.js) over the test server: the refresh button
// shows only while the last update failed, and a click fetches again. Needs a display, so it
// skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, test, until } from './harness.js';

needs_display();

const { read } = await import('lunebar');
const wx = await import('../../examples/weather.js');
const { opened, with_class } = await import('./tree.js');

const base = host.http_server();
const forecast_reply = /** @type {string} */ (await read('fixtures/weather/forecast_berlin.json'));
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

await run();
