// w.weather (builtins.md, #233) against recorded Open-Meteo and Nominatim
// replies (fixtures/weather/, Berlin on 10 December 2026, 15:30 local): shaping, the next hours
// across midnight, imperial units, night glyphs, and the forecast over the test server, which
// keeps its last value when a refresh fails and follows svc.location.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, reading, run, settle, test, thrown, until } from '../harness.js';

host.fake_service('location', { latitude: 52.52437, longitude: 13.41053, source: 'time_zone' });
const { dropdowns, format, read, w } = await import('lunebar');
// The weather's three modules, as one namespace.
const wx = {
    ...(await import('lunebar:/builtins/weather/data.js')),
    ...(await import('lunebar:/builtins/weather/forecast.js')),
    ...(await import('lunebar:/builtins/weather/weather.js')),
};
host.service_configure('location', { linger: 0 });

/** @type {Record<string, string>} */
const FIXTURES = {};
for (const name of [
    'forecast_berlin',
    'forecast_berlin_imperial',
    'geocoding_berlin',
    'reverse_berlin',
]) {
    FIXTURES[name] = /** @type {string} */ (await read(`../fixtures/weather/${name}.json`));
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
    const { code, temp, feels_like, humidity, wind, gusts } = metric.now;
    assert_eq([code, temp, feels_like, humidity, wind, gusts], [61, 8, 4, 92, 'SSW 16 km/h', 34]);
    assert_eq(
        metric.days.map((d) => [d.high, d.low, d.rain, d.uv]),
        [
            [9, 4, 100, 1],
            [4, 0, 90, 1],
            [1, 0, 70, 1],
        ],
    );
    assert_eq([metric.quarters.length, metric.quarters[0].mm], [24, 0.4]);
    assert_eq(Object.is(metric.days[2].low, 0), true, 'no -0');
    assert_eq(format.time(metric.days[0].date, '%H:%M %d', { timezone: ZONE }), '00:00 10');
    assert_eq(metric.hours.length, 72);
});

test('imperial units: Fahrenheit and mph', () => {
    const f = wx.shape(reply('forecast_berlin_imperial'), /** @type {any} */ (BERLIN), 'imperial');
    assert_eq(
        [f.unit, f.speed_unit, f.now.temp, f.now.wind, f.now.gusts],
        ['F', 'mph', 46, 'SSW 10 mph', 21],
    );
    assert_eq(
        wx.tooltip_of(f, f.quarters[0].at),
        'Berlin: Light rain, 46°F, feels like 40°\nRain until 21:45',
    );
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

test('night turns at sunrise and sunset, with its icons', () => {
    const { sunrise, sunset } = metric.days[0];
    assert_eq(
        [sunrise - 1, sunrise, sunset - 1, sunset].map((t) => wx.is_night(metric, t)),
        [true, false, false, true],
    );
    assert_eq(wx.next_sun(metric, false, at(12)), { name: 'Sunset', at: sunset });
    assert_eq(wx.next_sun(metric, true, sunset), { name: 'Sunrise', at: metric.days[1].sunrise });
    assert_eq(wx.is_night(metric, at(24 * 4)), metric.now.night, "past the days, the reply's own");
    assert_eq(
        [wx.condition(0, false).icon.value, wx.condition(0, true).icon.value],
        ['weather_clear', 'weather_clear_night'],
    );
    const { text, kind, icon } = wx.condition(2, true);
    assert_eq([text, kind, icon.value], ['Partly cloudy', 'cloudy', 'weather_partly_cloudy_night']);
    assert_eq(wx.condition(-1, false).icon.value, 'weather_unknown');
    assert_eq(wx.condition(95, false).kind, 'storm');
});

test('the rain outlook: when it starts or stops, within six hours', () => {
    const start = metric.quarters[0].at;
    assert_eq(wx.rain_outlook(metric, start + 60_000), 'Rain until 21:45', 'from the recording');
    /** @param {number[]} mm @param {number} [code] */
    const with_quarters = (mm, code = 61) => ({
        ...metric,
        quarters: mm.map((v, i) => ({ at: start + i * 900_000, mm: v })),
        hours: metric.hours.map((h) => ({ ...h, code })),
    });
    const dry = Array(24).fill(0);
    assert_eq(wx.rain_outlook(with_quarters(dry), start), 'Dry for the next 6 h');
    assert_eq(wx.rain_outlook(with_quarters([0]), start), 'Dry for the next 15 min');
    assert_eq(wx.rain_outlook(with_quarters([0, 0, 0, 0]), start + 20_000), 'Dry for the next 1 h');
    assert_eq(wx.rain_outlook(with_quarters([0, 0]), start + 1_000_000), 'Dry for the next 13 min');
    assert_eq(wx.rain_outlook(with_quarters([0, 0, 0.3, 0.5]), start), 'Rain from 17:00');
    assert_eq(wx.rain_outlook(with_quarters([0.2, 0.2], 71), start), 'Snow for the next 30 min');
    assert_eq(wx.rain_outlook(with_quarters([]), start), null);
    assert_eq(wx.rain_outlook(with_quarters(dry), start + 7 * 3_600_000), null, 'past the data');
});

test("the UV index: today's highest, tomorrow's after sunset", () => {
    const f = { ...metric, days: metric.days.map((d, i) => ({ ...d, uv: i + 3 })) };
    assert_eq(wx.uv_max(f, f.days[0].sunset - 1), 3);
    assert_eq(wx.uv_max(f, f.days[0].sunset), 4);
    assert_eq(wx.uv_max(f, f.days[2].sunset), null);
});

test('the days: names, and the condition with its total', () => {
    assert_eq(
        metric.days.map((d, i) => wx.day_name(d, i, ZONE)),
        ['Today', 'Tomorrow', format.time(metric.days[2].date, '%A', { timezone: ZONE })],
    );
    assert_eq(
        metric.days.map((d) => d.summary),
        ['Light showers · 12 mm', 'Light showers · 5 mm', 'Light snow · 0.5 cm'],
        'snow as snow only on a snowy day',
    );
    const imperial = wx.shape(
        reply('forecast_berlin_imperial'),
        /** @type {any} */ (BERLIN),
        'imperial',
    );
    assert_eq(
        imperial.days.map((d) => d.summary),
        ['Light showers · 0.45 in', 'Light showers · 0.19 in', 'Light snow · 0.19 in'],
    );
    assert_eq(wx.day_summary(0, 0.05, 0, false), 'Clear sky', 'a trace is dry');
    assert_eq(wx.day_summary(65, 23.4, 0, false), 'Heavy rain · 23 mm');
});

test('places: geocoded, reverse-geocoded, a zone city, and where they came from', () => {
    const p = wx.geocode_place(reply('geocoding_berlin'), 'Berlin');
    assert_eq([p.name, p.latitude, p.origin], ['Berlin, State of Berlin', 52.52437, 'pinned']);
    assert_eq(thrown(() => wx.geocode_place({}, 'Nowhere')).message.includes("'Nowhere'"), true);
    assert_eq(wx.reverse_place(reply('reverse_berlin')), 'Berlin');
    assert_eq(wx.reverse_place({ address: { town: 'Bonn', state: 'NRW' } }), 'Bonn, NRW');
    assert_eq(wx.zone_city('America/New_York'), 'New York');
    assert_eq(wx.origin_note({ ...metric, origin: 'time_zone' }), ' · from your time zone');
    assert_eq(wx.origin_note({ ...metric, origin: 'geoclue' }), '', 'a fix needs no note');
    assert_eq(wx.compass(350), 'N');
    assert_eq(Math.round(wx.km_between(BERLIN, { latitude: 52.52, longitude: 13.45 })), 3);
});

test('w.weather and bar.dropdowns.weather check their options', () => {
    assert_eq(
        // @ts-expect-error: misspelt on purpose
        thrown(() => w.weather({ locaton: 'x' })).message,
        "w.weather: 'locaton' is not an option (did you mean 'location'?)",
    );
    const dropdown = thrown(() =>
        dropdowns.weather({ refresh: /** @type {any} */ (true) }),
    ).message;
    assert_eq(dropdown.startsWith('bar.dropdowns.weather:'), true, dropdown);
});

const base = host.http_server();
const api = {
    forecast: `${base}/forecast`,
    geocoding: `${base}/geocoding`,
    reverse: `${base}/reverse`,
};
/** @param {string} path */
const hits = (path) => host.http_hits().filter((h) => h.path === path);

/** @param {import('lunebar:/builtins/weather/data.js').Weather} w */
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
    const f = /** @type {import('lunebar:/builtins/weather/data.js').Forecast} */ (
        w.forecast.peek()
    );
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
    const place = () => {
        const f = /** @type {import('lunebar:/builtins/weather/data.js').Forecast} */ (
            w.forecast.peek()
        );
        return [f.place, f.origin];
    };
    assert_eq(place(), ['Berlin', 'time_zone']);
    host.fake_service('location', {
        latitude: 52.52,
        longitude: 13.4,
        accuracy: 3000,
        source: 'geoclue',
    });
    await until(() => place()[1] === 'geoclue');
    assert_eq(place(), ['Berlin', 'geoclue'], 'named by Nominatim');
    const fetched = hits('/forecast').length;
    host.fake_service('location', {
        latitude: 52.53,
        longitude: 13.41,
        accuracy: 3000,
        source: 'geoclue',
    });
    await settle();
    assert_eq(
        [hits('/forecast').length, hits('/reverse').length],
        [fetched, 1],
        'drift is no move',
    );
    host.fake_service('location', {
        latitude: 48.14,
        longitude: 11.58,
        accuracy: 3000,
        source: 'geoclue',
    });
    await until(() => hits('/reverse').length === 2);
    stop();
});

test('no location: the forecast waits, with no error, and fetches once there is one', async () => {
    host.http_route('/forecast', { body: fixture('forecast_berlin') });
    host.fake_service('location', null);
    const w = wx.forecast({ units: 'metric', api });
    const stop = reading(() => w.forecast.get());
    const fetched = hits('/forecast').length;
    await settle();
    assert_eq(
        [w.forecast.pending.peek(), w.forecast.error.peek(), w.located.peek()],
        [true, null, false],
    );
    assert_eq(hits('/forecast').length, fetched, 'nothing fetched');
    host.fake_service('location', { latitude: 52.52437, longitude: 13.41053, source: 'time_zone' });
    await until(() => !w.forecast.pending.peek());
    assert_eq(w.forecast.error.peek(), null);
    stop();
});

test('a null location follows svc.location, as an absent one does', async () => {
    host.http_route('/forecast', { body: fixture('forecast_berlin') });
    const w = wx.forecast({ location: null, units: 'metric', api });
    const stop = reading(() => w.forecast.get());
    await until(() => !w.forecast.pending.peek());
    assert_eq([w.located.peek(), w.forecast.error.peek()], [true, null]);
    stop();
});

await run();
