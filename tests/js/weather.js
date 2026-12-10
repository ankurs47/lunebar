// The weather example (examples/weather.js, #233) against recorded Open-Meteo and Nominatim
// replies (fixtures/weather/, Berlin on 10 December 2026, 15:30 local): shaping, the next hours
// across midnight, imperial units, night glyphs, and the forecast over the test server, which
// keeps its last value when a refresh fails and follows svc.location.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, reading, run, settle, test, thrown, until } from './harness.js';

host.fake_location({ latitude: 52.52437, longitude: 13.41053, source: 'time_zone' });
const { format, read } = await import('lunebar');
const wx = await import('../../examples/weather.js');
host.service_configure('location', { linger: 0 });

/** @type {Record<string, string>} */
const FIXTURES = {};
for (const name of [
    'forecast_berlin',
    'forecast_berlin_imperial',
    'geocoding_berlin',
    'reverse_berlin',
]) {
    FIXTURES[name] = /** @type {string} */ (await read(`fixtures/weather/${name}.json`));
}
/** @param {string} name */
const fixture = (name) => FIXTURES[name];
/** @param {string} name */
const reply = (name) => JSON.parse(fixture(name));

const BERLIN = { latitude: 52.52437, longitude: 13.41053, name: 'Berlin', origin: 'pinned' };
const ZONE = 'Europe/Berlin';
const metric = wx.shape(reply('forecast_berlin'), /** @type {any} */ (BERLIN), 'metric');
/** Today's midnight in Berlin, and `h` hours after it. @param {number} h */
const at = (h) => metric.days[0].date + h * 3_600_000;

test('a reply is shaped once: rounded, in ms, with the wind as a compass point', () => {
    assert_eq([metric.place, metric.unit, metric.timezone], ['Berlin', 'C', ZONE]);
    const { code, temp, feels_like, humidity, wind, uv } = metric.now;
    assert_eq([code, temp, feels_like, humidity, wind, uv], [61, 8, 4, 92, 'SSW 14 km/h', 0]);
    assert_eq(
        metric.days.map((d) => [d.high, d.low, d.rain]),
        [
            [9, 4, 100],
            [4, 0, 83],
            [1, 0, 41],
        ],
    );
    assert_eq(Object.is(metric.days[2].low, 0), true, 'no -0');
    assert_eq(format.time(metric.days[0].date, '%H:%M %d', { timezone: ZONE }), '00:00 10');
    assert_eq(metric.hours.length, 72);
});

test('imperial units: Fahrenheit and mph', () => {
    const f = wx.shape(reply('forecast_berlin_imperial'), /** @type {any} */ (BERLIN), 'imperial');
    assert_eq([f.unit, f.speed_unit, f.now.temp, f.now.wind], ['F', 'mph', 45, 'SSW 9 mph']);
    assert_eq(wx.tooltip_of(f), 'Berlin: Light rain, 45°F, feels like 40°');
    const q = wx.forecast_query(/** @type {any} */ (BERLIN), 'imperial');
    assert_eq([q.temperature_unit, q.wind_speed_unit], ['fahrenheit', 'mph']);
    const m = wx.forecast_query(/** @type {any} */ (BERLIN), 'metric');
    assert_eq([m.temperature_unit, m.wind_speed_unit], [null, null]);
    assert_eq([wx.units_of('2\n'), wx.units_of('1\n')], ['imperial', 'metric']);
});

test('the next hours: six from the current hour, across midnight', () => {
    const labels = wx
        .next_hours(metric, at(21.5))
        .map((h) => format.time(h.at, '%H', { timezone: ZONE }));
    assert_eq(labels, ['21', '22', '23', '00', '01', '02']);
    assert_eq(wx.next_hours(metric, at(15.5))[0].at, at(15), 'the current hour counts');
    assert_eq(
        wx.next_hours(metric, at(21.5)).map((h) => h.night),
        [true, true, true, true, true, true],
    );
});

test('night turns at sunrise and sunset, with its glyphs', () => {
    const { sunrise, sunset } = metric.days[0];
    assert_eq(
        [sunrise - 1, sunrise, sunset - 1, sunset].map((t) => wx.is_night(metric, t)),
        [true, false, false, true],
    );
    assert_eq(wx.next_sun(metric, false, at(12)), { name: 'Sunset', at: sunset });
    assert_eq(wx.next_sun(metric, true, sunset), { name: 'Sunrise', at: metric.days[1].sunrise });
    assert_eq(wx.is_night(metric, at(24 * 4)), metric.now.night, "past the days, the reply's own");
    assert_eq(
        [wx.condition(0, false).glyph, wx.condition(0, true).glyph],
        ['\u{E30D}', '\u{E32B}'],
    );
    assert_eq(wx.condition(2, true), { text: 'Partly cloudy', kind: 'cloudy', glyph: '\u{E37E}' });
    assert_eq(wx.condition(95, false).kind, 'storm');
});

test('the days: names, and a scale all ranges share', () => {
    assert_eq(
        metric.days.map((d, i) => wx.day_name(d, i, ZONE)),
        ['Today', 'Tomorrow', format.time(metric.days[2].date, '%A', { timezone: ZONE })],
    );
    assert_eq(wx.day_scale(metric.days), { min: 0, max: 9 });
});

test('places: geocoded, reverse-geocoded, a zone city, and where they came from', () => {
    const p = wx.geocode_place(reply('geocoding_berlin'), 'Berlin');
    assert_eq([p.name, p.latitude, p.origin], ['Berlin, State of Berlin', 52.52437, 'pinned']);
    assert_eq(thrown(() => wx.geocode_place({}, 'Nowhere')).message.includes("'Nowhere'"), true);
    assert_eq(wx.reverse_place(reply('reverse_berlin')), 'Berlin');
    assert_eq(wx.reverse_place({ address: { town: 'Bonn', state: 'NRW' } }), 'Bonn, NRW');
    assert_eq(wx.zone_city('America/New_York'), 'New York');
    assert_eq(wx.place_title({ ...metric, origin: 'time_zone' }), 'Berlin · from your time zone');
    assert_eq(wx.compass(350), 'N');
    assert_eq(Math.round(wx.km_between(BERLIN, { latitude: 52.52, longitude: 13.45 })), 3);
});

test('options are checked', () => {
    assert_eq(
        thrown(() => wx.forecast({ units: /** @type {any} */ ('kelvin') })).message.includes(
            'units',
        ),
        true,
    );
    assert_eq(
        thrown(() => wx.forecast(/** @type {any} */ ({ locaton: 'x' }))).message.includes(
            'locaton',
        ),
        true,
    );
});

const base = host.http_server();
const api = {
    forecast: `${base}/forecast`,
    geocoding: `${base}/geocoding`,
    reverse: `${base}/reverse`,
};
/** @param {string} path */
const hits = (path) => host.http_hits().filter((h) => h.path === path);

/** @param {import('../../examples/weather.js').Weather} w */
async function loaded(w) {
    const stop = reading(() => w.forecast.get());
    await until(() => !w.forecast.pending.peek());
    return stop;
}

test('a place name is geocoded once; a failed refresh keeps the last forecast', async () => {
    host.http_route('/geocoding', { body: fixture('geocoding_berlin') });
    host.http_route('/forecast', { body: fixture('forecast_berlin') });
    const w = wx.forecast({ location: 'Berlin', units: 'metric', api });
    const stop = await loaded(w);
    const f = /** @type {import('../../examples/weather.js').Forecast} */ (w.forecast.peek());
    assert_eq([f.place, f.now.temp], ['Berlin, State of Berlin', 8]);
    assert_eq(hits('/forecast').at(-1)?.query.includes('latitude=52.52437'), true);
    host.http_route('/forecast', { status: 500, body: 'down' });
    w.forecast.refresh();
    await until(() => w.forecast.error.peek() !== null);
    assert_eq(w.forecast.peek(), f, 'the last forecast stays');
    assert_eq(hits('/geocoding').length, 1, 'geocoded once');
    stop();
});

test('without a location: the time zone, then a GeoClue fix named by Nominatim', async () => {
    host.http_route('/forecast', { body: fixture('forecast_berlin') });
    host.http_route('/reverse', { body: fixture('reverse_berlin') });
    const w = wx.forecast({ units: 'metric', api });
    const stop = await loaded(w);
    const place = () => wx.place_title(/** @type {any} */ (w.forecast.peek()));
    assert_eq(place(), 'Berlin · from your time zone');
    host.fake_location({ latitude: 52.52, longitude: 13.4, accuracy: 3000, source: 'geoclue' });
    await until(() => place() === 'Berlin · from your location');
    const fetched = hits('/forecast').length;
    host.fake_location({ latitude: 52.53, longitude: 13.41, accuracy: 3000, source: 'geoclue' });
    await settle();
    assert_eq(
        [hits('/forecast').length, hits('/reverse').length],
        [fetched, 1],
        'drift is no move',
    );
    host.fake_location({ latitude: 48.14, longitude: 11.58, accuracy: 3000, source: 'geoclue' });
    await until(() => hits('/reverse').length === 2);
    stop();
});

test('no location fails the forecast', async () => {
    host.fake_location(null);
    const w = wx.forecast({ units: 'metric', api });
    const stop = reading(() => w.forecast.get());
    await until(() => w.forecast.error.peek() !== null);
    assert_eq(String(w.forecast.error.peek()).includes('No location'), true);
    stop();
});

await run();
