// The `bar.service` example in api.html ("Custom services"): a station with a polled feed and a
// WebSocket feed, over the test server (`/readings`, and `/ws`, which echoes).
import { host } from 'lunebar:/lunebar/core/host.js';
import { effect, http, service, sleep, ws } from 'lunebar';
import { assert_eq, run, test, until } from '../harness.js';

const API = host.http_server();
const SOCKET = `${API.replace('http', 'ws')}/ws`;
host.http_route('/readings', { body: JSON.stringify({ temp: 21 }) });

const station = service('station', ({ available, feed }) => {
    const readings = feed('readings', function* ({ ready }) {
        while (true) {
            const reading = /** @type {{ temp: number }} */ (yield http.json(`${API}/readings`));
            temp.set(reading.temp);
            ready();
            yield sleep('10m');
        }
    });
    const live = feed('live', ({ ready }) => {
        ws(SOCKET, {
            on_open: () => {
                available.set(true);
                ready();
            },
            on_message: (alert) => alerts.update((all) => [...all, alert].slice(-5)),
            on_close: () => available.set(false),
        });
    });
    const temp = readings.state(/** @type {number | null} */ (null));
    const alerts = live.state(/** @type {any[]} */ ([]));
    return { temp, alerts };
});

test('a polled feed fills its signal while it is read', async () => {
    assert_eq(station.temp.pending.get(), true, 'pending before it is read');
    effect(() => station.temp.get());
    await until(() => station.temp.peek() === 21);
});

test('a socket feed fills its signal with what arrives', async () => {
    effect(() => station.alerts.get());
    await until(() => station.alerts.peek() !== null && !station.alerts.pending.get());
    host.ws_push('{"level":"high"}');
    await until(() => station.alerts.peek().length === 1);
    assert_eq(station.alerts.peek(), [{ level: 'high' }]);
});

await run();
