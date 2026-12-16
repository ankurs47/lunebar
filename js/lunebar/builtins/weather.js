// `w.weather` (builtins.md): the condition's icon and the temperature from Open-Meteo, and a
// forecast dropdown (`bar.dropdowns.weather`): the place, now, its details, the next six hours and
// three days. Without a `location` it follows `svc.location`, naming a GeoClue fix through
// OpenStreetMap's Nominatim (once per move) and a time-zone guess by the zone's city; hidden
// without a location.

import {
    AbortError,
    check,
    derive,
    exec,
    format,
    http,
    icon,
    poll,
    state,
    svc,
    w,
} from '../index.js';
import { TIME_FORMAT } from './calendar.js';

/**
 * @template T @typedef {import('../signal.js').Signal<T>} Signal
 */
/** @typedef {import('../async_derive.js').AsyncDerive} AsyncDerive */
/** @typedef {import('../icons/icon.js').IconRef} IconRef */
/** @typedef {'metric' | 'imperial'} Units */
/** @typedef {'pinned' | 'geoclue' | 'time_zone'} Origin */
/** @typedef {'clear' | 'cloudy' | 'fog' | 'rain' | 'snow' | 'storm'} Kind */

/**
 * Where to fetch: Open-Meteo's two APIs (it can be self-hosted) and Nominatim's.
 *
 * @typedef {object} Api
 * @property {string} forecast
 * @property {string} geocoding
 * @property {string} reverse
 */

/**
 * @typedef {object} Place
 * @property {number} latitude
 * @property {number} longitude
 * @property {string | null} name `null`: the forecast's time zone's city
 * @property {Origin} origin
 */

/**
 * @typedef {object} Hour
 * @property {number} at ms since the epoch
 * @property {number} temp
 * @property {number} rain percent
 * @property {number} code a WMO code
 * @property {boolean} night
 */

/**
 * @typedef {object} Day
 * @property {number} date the day's start, ms since the epoch
 * @property {number} code
 * @property {number} high
 * @property {number} low
 * @property {number} rain the day's highest chance, percent
 * @property {number} sunrise ms since the epoch
 * @property {number} sunset ms since the epoch
 * @property {number} uv the day's highest UV index
 * @property {string} summary the condition and its total: `Light showers · 12 mm`
 */

/**
 * @typedef {object} Quarter 15 minutes' precipitation
 * @property {number} at its start, ms since the epoch
 * @property {number} mm
 */

/**
 * A reply, shaped once: what's shown, rounded, in ms and the place's time zone.
 *
 * @typedef {object} Forecast
 * @property {string} place
 * @property {Origin} origin
 * @property {string} timezone IANA
 * @property {'C' | 'F'} unit
 * @property {string} speed_unit
 * @property {{ code: number, temp: number, feels_like: number, humidity: number,
 *   wind: string, gusts: number, night: boolean }} now
 * @property {Day[]} days
 * @property {Hour[]} hours
 * @property {Quarter[]} quarters the next six hours' precipitation
 */

/**
 * @typedef {object} Weather
 * @property {AsyncDerive} forecast a poll of the `Forecast`
 * @property {Signal<boolean>} night whether it's night at the place, turning at sunrise and sunset
 * @property {Signal<number>} clock now, by the minute
 * @property {Signal<boolean>} located `false` while no source knows where the machine is
 */

/** @type {Api} */
export const OPEN_METEO = Object.freeze({
    forecast: 'https://api.open-meteo.com/v1/forecast',
    geocoding: 'https://geocoding-api.open-meteo.com/v1/search',
    reverse: 'https://nominatim.openstreetmap.org/reverse',
});

/** How far a location moves before the forecast follows it. */
const MOVE_KM = 3;
const HOUR_MS = 3_600_000;
const QUARTER_MS = HOUR_MS / 4;
/** 15 minutes' precipitation that counts as wet: the smallest amount reported. */
const WET_MM = 0.1;
/** Rounded, without `-0`. @param {number} x */
const round = (x) => Math.round(x) || 0;

/**
 * `w.weather`'s and `bar.dropdowns.weather`'s own options, typed as `WeatherOptions` (below).
 *
 * @type {{ [K in keyof Required<WeatherOptions>]:
 *   import('../checks.js').Check<WeatherOptions[K] | null> }}
 */
export const OPTIONS = {
    location: check.optional(location_check),
    units: check.optional(check.one_of('metric', 'imperial')),
    refresh: check.optional(duration_check),
    api: check.optional(api_check),
};

/**
 * @typedef {{ location?: string | { latitude: number, longitude: number, name?: string },
 *   units?: Units, refresh?: number | string, api?: Partial<Api> }} WeatherOptions
 */

/**
 * The forecast for `location` (a place name, coordinates, or `svc.location`), refetched every
 * `refresh` and when the place moves. Its options are checked by its callers.
 *
 * @param {WeatherOptions} [options]
 * @returns {Weather}
 */
export function forecast(options = {}) {
    const api = { ...OPEN_METEO, ...options.api };
    const place = place_of(options.location, api);
    const units = options.units ? state(options.units) : locale_units();
    const data = poll(options.refresh ?? '10m', function* () {
        const p = place_now(place);
        const u = units.get();
        const query = forecast_query(p, u);
        return shape(/** @type {Reply} */ (yield http.json(api.forecast, { query })), p, u);
    });
    const clock = poll(60, () => Date.now(), { align: true, init: Date.now() });
    const night = derive(() => is_night(/** @type {Forecast} */ (data.get()), clock.get()));
    const located = derive(() => place.get() !== null);
    return { forecast: data, night, clock, located };
}

/** @param {unknown} v */
function location_check(v) {
    if (typeof v === 'string' && v.trim()) return null;
    const p = /** @type {{ latitude?: unknown, longitude?: unknown, name?: unknown }} */ (v);
    const ok =
        typeof v === 'object' &&
        v !== null &&
        typeof p.latitude === 'number' &&
        typeof p.longitude === 'number' &&
        (p.name === undefined || typeof p.name === 'string');
    return ok ? null : "a place name or { latitude, longitude, name }, such as 'Berlin'";
}

/** @param {unknown} v */
function duration_check(v) {
    return typeof v === 'number' || typeof v === 'string' ? null : "a duration, such as '10m'";
}

/** @param {unknown} v */
function api_check(v) {
    if (typeof v !== 'object' || v === null) return 'an object of URLs';
    const keys = Object.keys(OPEN_METEO);
    for (const [key, url] of Object.entries(v)) {
        if (!keys.includes(key) || typeof url !== 'string') return `URLs for ${keys.join(', ')}`;
    }
    return null;
}

// The place

/**
 * The place as a signal: pinned coordinates as they are, a name geocoded once, else
 * `svc.location` (`null` without one).
 *
 * @param {string | { latitude: number, longitude: number, name?: string } | undefined} location
 * @param {Api} api
 * @returns {Signal<Place | null>}
 */
function place_of(location, api) {
    if (location === undefined) return automatic_place(api);
    if (typeof location === 'string') return geocoded(location, api);
    const { latitude, longitude, name = null } = location;
    return state({ latitude, longitude, name, origin: /** @type {Origin} */ ('pinned') });
}

/** Never set: reading it keeps a run pending (api.md, Pending). */
const nowhere = /** @type {Signal<Place>} */ (state());

/**
 * The place a run fetches for: waits while it's pending or there's no location (the widget hides
 * then; no location is no failure), and fails with its error.
 *
 * @param {Signal<Place | null>} place
 */
function place_now(place) {
    const failed = 'error' in place ? /** @type {AsyncDerive} */ (place).error.get() : null;
    if (failed && place.pending.get()) throw failed;
    return place.get() ?? nowhere.get();
}

/**
 * @param {string} name
 * @param {Api} api
 */
function geocoded(name, api) {
    return derive(function* () {
        const query = { name, count: 1, format: 'json' };
        return geocode_place(
            /** @type {GeocodeReply} */ (yield http.json(api.geocoding, { query })),
            name,
        );
    });
}

/**
 * @typedef {{ results?: { name: string, admin1?: string, latitude: number,
 *   longitude: number }[] }} GeocodeReply
 */

/**
 * The first place in a geocoding reply.
 *
 * @param {GeocodeReply} reply
 * @param {string} name what was searched for
 * @returns {Place}
 */
export function geocode_place(reply, name) {
    const found = reply.results?.[0];
    if (!found) throw new Error(`Open-Meteo knows no place called '${name}'`);
    const shown =
        found.admin1 && found.admin1 !== found.name ? `${found.name}, ${found.admin1}` : found.name;
    return { latitude: found.latitude, longitude: found.longitude, name: shown, origin: 'pinned' };
}

/**
 * `svc.location`, moved only past `MOVE_KM`, with a GeoClue fix named by Nominatim.
 *
 * @param {Api} api
 */
function automatic_place(api) {
    const point = settled_point();
    return derive(function* () {
        const p = point.get();
        if (p === null) return null;
        const name = p.origin === 'geoclue' ? yield* reverse_name(p, api) : null;
        return { ...p, name };
    });
}

/**
 * `svc.location`'s point, kept until it moves `MOVE_KM` or changes source, so drift doesn't refetch.
 *
 * @returns {Signal<{ latitude: number, longitude: number, origin: Origin } | null>}
 */
function settled_point() {
    /** @type {{ latitude: number, longitude: number, origin: Origin } | null} */
    let last = null;
    return derive(() => {
        const l = svc.location;
        /** @type {{ latitude: number, longitude: number, origin: Origin } | null} */
        let p = null;
        if (l.available.get()) {
            const [latitude, longitude, origin] = [
                l.latitude.get(),
                l.longitude.get(),
                l.source.get(),
            ];
            // Set together with `available`; the checks are for the types.
            if (latitude !== null && longitude !== null && origin !== null) {
                p = { latitude, longitude, origin };
            }
        }
        const moved = !p || !last || last.origin !== p.origin || km_between(last, p) >= MOVE_KM;
        if (moved) last = p;
        return last;
    });
}

/**
 * The great-circle distance between two points, in km.
 *
 * @param {{ latitude: number, longitude: number }} a
 * @param {{ latitude: number, longitude: number }} b
 */
export function km_between(a, b) {
    const rad = Math.PI / 180;
    const dlat = (b.latitude - a.latitude) * rad;
    const dlon = (b.longitude - a.longitude) * rad;
    const h =
        Math.sin(dlat / 2) ** 2 +
        Math.cos(a.latitude * rad) * Math.cos(b.latitude * rad) * Math.sin(dlon / 2) ** 2;
    return 2 * 6371 * Math.asin(Math.sqrt(h));
}

/**
 * The town at a point from Nominatim, or `null` when it fails (the time zone's city stands in).
 *
 * @param {{ latitude: number, longitude: number }} p
 * @param {Api} api
 */
function* reverse_name(p, api) {
    const query = { lat: p.latitude, lon: p.longitude, format: 'jsonv2', zoom: 10 };
    try {
        return reverse_place(/** @type {ReverseReply} */ (yield http.json(api.reverse, { query })));
    } catch (e) {
        if (e instanceof AbortError) throw e;
        console.warn(`weather: no name for the location (${describe(e)})`);
        return null;
    }
}

/** @typedef {{ name?: string, address?: Record<string, string> }} ReverseReply */

/**
 * A reverse reply's town, with its state when it has one.
 *
 * @param {ReverseReply} reply
 */
export function reverse_place(reply) {
    const a = reply.address ?? {};
    const town = a.city ?? a.town ?? a.village ?? a.municipality ?? reply.name ?? null;
    if (!town) return null;
    return a.state && a.state !== town ? `${town}, ${a.state}` : town;
}

/** @param {unknown} e */
function describe(e) {
    return (e && typeof e === 'object' && 'reason' in e && e.reason) || String(e);
}

/**
 * The locale's measurement system (`LC_MEASUREMENT`), not where the machine is, so a trip
 * abroad doesn't flip units: pending until `locale` answers, metric if it fails.
 *
 * @returns {Signal<Units>}
 */
function locale_units() {
    /** @type {import('../signal.js').State<Units>} */
    const units = state();
    exec(['locale', 'measurement'], { timeout: 5 }).then(
        (r) => units.set(units_of(r.stdout)),
        (e) => {
            console.warn(`weather: the locale's units are unknown (${describe(e)}); metric`);
            units.set('metric');
        },
    );
    return units;
}

/**
 * `locale measurement`'s answer as units: 2 is the US system.
 *
 * @param {string} stdout
 * @returns {Units}
 */
export function units_of(stdout) {
    return stdout.trim() === '2' ? 'imperial' : 'metric';
}

// The forecast

/**
 * @param {Place} p
 * @param {Units} units
 */
export function forecast_query(p, units) {
    return {
        latitude: p.latitude,
        longitude: p.longitude,
        timezone: 'auto',
        timeformat: 'unixtime',
        forecast_days: 3,
        current:
            'temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,is_day,' +
            'wind_speed_10m,wind_direction_10m,wind_gusts_10m',
        hourly: 'temperature_2m,precipitation_probability,weather_code,is_day',
        daily:
            'weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,' +
            'sunrise,sunset,uv_index_max,precipitation_sum,snowfall_sum',
        minutely_15: 'precipitation',
        forecast_minutely_15: 24,
        temperature_unit: units === 'imperial' ? 'fahrenheit' : null,
        wind_speed_unit: units === 'imperial' ? 'mph' : null,
        precipitation_unit: units === 'imperial' ? 'inch' : null,
    };
}

/**
 * @typedef {object} Reply
 * @property {string} timezone
 * @property {Record<string, number>} current
 * @property {Record<string, number[]>} hourly
 * @property {Record<string, number[]>} daily
 * @property {{ time: number[], precipitation: number[] }} [minutely_15]
 */

/**
 * A forecast reply shaped for display.
 *
 * @param {Reply} reply
 * @param {Place} place
 * @param {Units} units
 * @returns {Forecast}
 */
export function shape(reply, place, units) {
    const imperial = units === 'imperial';
    return {
        place: place.name ?? zone_city(reply.timezone),
        origin: place.origin,
        timezone: reply.timezone,
        unit: imperial ? 'F' : 'C',
        speed_unit: imperial ? 'mph' : 'km/h',
        now: shape_now(reply.current, imperial ? 'mph' : 'km/h'),
        days: shape_days(reply.daily, imperial),
        hours: shape_hours(reply.hourly),
        quarters: shape_quarters(reply.minutely_15, imperial ? 25.4 : 1),
    };
}

/**
 * @param {Record<string, number>} c
 * @param {string} speed_unit
 */
function shape_now(c, speed_unit) {
    return {
        code: c.weather_code,
        temp: round(c.temperature_2m),
        feels_like: round(c.apparent_temperature),
        humidity: round(c.relative_humidity_2m),
        wind: `${compass(c.wind_direction_10m)} ${round(c.wind_speed_10m)} ${speed_unit}`,
        gusts: round(c.wind_gusts_10m),
        night: c.is_day === 0,
    };
}

/** @param {Record<string, number[]>} d @param {boolean} imperial @returns {Day[]} */
function shape_days(d, imperial) {
    return d.time.map((t, i) => ({
        date: t * 1000,
        code: d.weather_code[i],
        high: round(d.temperature_2m_max[i]),
        low: round(d.temperature_2m_min[i]),
        rain: d.precipitation_probability_max[i] ?? 0,
        sunrise: d.sunrise[i] * 1000,
        sunset: d.sunset[i] * 1000,
        uv: round(d.uv_index_max[i] ?? 0),
        summary: day_summary(
            d.weather_code[i],
            d.precipitation_sum?.[i] ?? 0,
            d.snowfall_sum?.[i] ?? 0,
            imperial,
        ),
    }));
}

/**
 * 15-minute amounts in mm, whatever unit the reply used.
 *
 * @param {Reply['minutely_15']} m
 * @param {number} to_mm
 * @returns {Quarter[]}
 */
function shape_quarters(m, to_mm) {
    return (m?.time ?? []).map((t, i) => ({
        at: t * 1000,
        mm: (m?.precipitation[i] ?? 0) * to_mm,
    }));
}

/**
 * A day's condition and its total: `Light showers · 12 mm`, `Light snow · 0.5 cm`; snow as
 * snow on a snowy day, else what falls in all. Amounts in mm and cm, or inches.
 *
 * @param {number} code
 * @param {number} total precipitation, mm or inches
 * @param {number} snow snowfall, cm or inches
 * @param {boolean} imperial
 */
export function day_summary(code, total, snow, imperial) {
    const { text, kind } = condition(code, false);
    const least = imperial ? 0.01 : 0.1;
    if (kind === 'snow' && snow >= least) {
        return `${text} · ${amount_text(snow, imperial)} ${imperial ? 'in' : 'cm'}`;
    }
    if (total < least) return text;
    return `${text} · ${amount_text(total, imperial)} ${imperial ? 'in' : 'mm'}`;
}

/**
 * An amount to a sensible precision: whole mm or cm from 1, tenths below; inches to hundredths
 * below 1, tenths above.
 *
 * @param {number} v
 * @param {boolean} imperial
 */
function amount_text(v, imperial) {
    const digits = imperial ? (v < 1 ? 2 : 1) : v < 1 ? 1 : 0;
    return String(Number(v.toFixed(digits)));
}

/** @param {Record<string, number[]>} h @returns {Hour[]} */
function shape_hours(h) {
    return h.time.map((t, i) => ({
        at: t * 1000,
        temp: round(h.temperature_2m[i]),
        rain: h.precipitation_probability[i] ?? 0,
        code: h.weather_code[i],
        night: h.is_day[i] === 0,
    }));
}

/**
 * A time zone's city, as a place name: `America/New_York` is New York.
 *
 * @param {string} zone
 */
export function zone_city(zone) {
    return (zone.split('/').at(-1) ?? zone).replaceAll('_', ' ');
}

/**
 * A direction in degrees as one of 16 compass points.
 *
 * @param {number} degrees
 */
export function compass(degrees) {
    const points = 'N NNE NE ENE E ESE SE SSE S SSW SW WSW W WNW NW NNW'.split(' ');
    return points[Math.round((((degrees % 360) + 360) % 360) / 22.5) % 16];
}

/**
 * Whether `now` is between a sunset and the next sunrise; the reply's own `is_day` once `now`
 * is past the forecast's days.
 *
 * @param {Forecast} f
 * @param {number} now ms since the epoch
 */
export function is_night(f, now) {
    const last = f.days.at(-1);
    if (!last || now >= last.date + 24 * HOUR_MS) return f.now.night;
    return !f.days.some((d) => d.sunrise <= now && now < d.sunset);
}

/**
 * Six hourly slots from the one `now` is in, across midnight.
 *
 * @param {Forecast} f
 * @param {number} now ms since the epoch
 */
export function next_hours(f, now) {
    return f.hours.filter((h) => h.at + HOUR_MS > now).slice(0, 6);
}

/**
 * The next sunrise by night and the next sunset by day, or `null` past the forecast.
 *
 * @param {Forecast} f
 * @param {boolean} night
 * @param {number} now
 * @returns {{ name: 'Sunrise' | 'Sunset', at: number } | null}
 */
export function next_sun(f, night, now) {
    const field = night ? 'sunrise' : 'sunset';
    const day = f.days.find((d) => d[field] > now);
    return day ? { name: night ? 'Sunrise' : 'Sunset', at: day[field] } : null;
}

/**
 * The highest UV index of today's daylight, or tomorrow's once today's sun has set.
 *
 * @param {Forecast} f
 * @param {number} now
 */
export function uv_max(f, now) {
    return f.days.find((d) => d.sunset > now)?.uv ?? null;
}

/**
 * When precipitation starts or stops within the next six hours, from 15-minute amounts:
 * `Rain from 17:15`, `Snow until 19:45`, `Dry for the next 6 h`; `null` without them.
 *
 * @param {Forecast} f
 * @param {number} now
 */
export function rain_outlook(f, now) {
    const quarters = f.quarters.filter((q) => q.at + QUARTER_MS > now);
    const first = quarters[0];
    const last = quarters.at(-1);
    if (!first || !last) return null;
    const wet = first.mm >= WET_MM;
    const change = quarters.find((q) => q.mm >= WET_MM !== wet);
    const what = precipitation_word(f, wet ? first.at : (change ?? first).at);
    if (!change) {
        const hours = Math.round((last.at + QUARTER_MS - now) / HOUR_MS);
        return `${wet ? what : 'Dry'} for the next ${hours} h`;
    }
    const time = clock_time(change.at, f.timezone);
    return wet ? `${what} until ${time}` : `${what} from ${time}`;
}

/**
 * `Snow` when the hour at `at` snows, else `Rain`.
 *
 * @param {Forecast} f
 * @param {number} at
 */
function precipitation_word(f, at) {
    const hour = f.hours.find((h) => h.at <= at && at < h.at + HOUR_MS);
    return hour && condition(hour.code, false).kind === 'snow' ? 'Snow' : 'Rain';
}

/**
 * A time of day in the place's time zone, as the calendar shows it: `17:15`.
 *
 * @param {number} at
 * @param {string} timezone
 */
function clock_time(at, timezone) {
    return format.time(at, TIME_FORMAT, { timezone });
}

// WMO codes

/** @type {[codes: number[], text: string[], kind: Kind, day: IconRef, night: IconRef][]} */
const CONDITIONS = [
    [[0], ['Clear sky'], 'clear', icon.weather_clear, icon.weather_clear_night],
    [[1], ['Mainly clear'], 'clear', icon.weather_clear, icon.weather_clear_night],
    [
        [2],
        ['Partly cloudy'],
        'cloudy',
        icon.weather_partly_cloudy,
        icon.weather_partly_cloudy_night,
    ],
    [[3], ['Overcast'], 'cloudy', icon.weather_cloudy, icon.weather_cloudy],
    [[45, 48], ['Fog', 'Rime fog'], 'fog', icon.weather_fog, icon.weather_fog],
    [
        [51, 53, 55],
        ['Light drizzle', 'Drizzle', 'Dense drizzle'],
        'rain',
        ...both(icon.weather_rain),
    ],
    [[56, 57], ['Freezing drizzle', 'Dense freezing drizzle'], 'rain', ...both(icon.weather_sleet)],
    [[61, 63, 65], ['Light rain', 'Rain', 'Heavy rain'], 'rain', ...both(icon.weather_pouring)],
    [[66, 67], ['Freezing rain', 'Heavy freezing rain'], 'rain', ...both(icon.weather_sleet)],
    [[71, 73, 75], ['Light snow', 'Snow', 'Heavy snow'], 'snow', ...both(icon.weather_snow)],
    [[77], ['Snow grains'], 'snow', ...both(icon.weather_snow)],
    [
        [80, 81, 82],
        ['Light showers', 'Showers', 'Violent showers'],
        'rain',
        ...both(icon.weather_rain),
    ],
    [[85, 86], ['Snow showers', 'Heavy snow showers'], 'snow', ...both(icon.weather_snow)],
    [[95], ['Thunderstorm'], 'storm', ...both(icon.weather_storm)],
    [
        [96, 99],
        ['Thunderstorm with hail', 'Thunderstorm with heavy hail'],
        'storm',
        ...both(icon.weather_hail),
    ],
];

/**
 * One icon by day and by night.
 *
 * @param {IconRef} i
 * @returns {[IconRef, IconRef]}
 */
function both(i) {
    return [i, i];
}

/**
 * A WMO code's text, kind (a CSS class) and icon, by day or night.
 *
 * @param {number} code
 * @param {boolean} night
 * @returns {{ text: string, kind: Kind, icon: IconRef }}
 */
export function condition(code, night) {
    for (const [codes, texts, kind, day, by_night] of CONDITIONS) {
        const i = codes.indexOf(code);
        if (i >= 0) return { text: texts[i], kind, icon: night ? by_night : day };
    }
    return { text: 'Unknown', kind: 'cloudy', icon: icon.weather_unknown };
}

const KINDS = /** @type {Kind[]} */ (['clear', 'cloudy', 'fog', 'rain', 'snow', 'storm']);

/**
 * A condition's kind and `night` as classes for `class:`: state hooks, not the look.
 *
 * @param {() => { code: number, night: boolean } | null} which
 */
function condition_classes(which) {
    /** @type {Record<string, () => boolean>} */
    const classes = { night: () => which()?.night ?? false };
    for (const kind of KINDS) {
        classes[kind] = () => {
            const c = which();
            return c !== null && condition(c.code, c.night).kind === kind;
        };
    }
    return classes;
}

/**
 * A condition's meaning as a tone: storms danger, a clear day's sun warning, rain, snow and a
 * clear night cool (info); cloud and fog carry none, their icon dims instead.
 *
 * @param {Kind} kind
 * @param {boolean} night
 * @returns {'danger' | 'warning' | 'info' | null}
 */
function condition_tone(kind, night) {
    if (kind === 'storm') return 'danger';
    if (kind === 'rain' || kind === 'snow') return 'info';
    if (kind === 'clear') return night ? 'info' : 'warning';
    return null;
}

// The bar

/**
 * `w.weather({ location, units, refresh, api })`. Its forecast is made once per call, so every
 * bar shares one.
 */
export const weather = w.define('weather', {
    options: OPTIONS,
    fixed: Object.keys(OPTIONS),
    setup: (_, options) => forecast(options),
    render(_, _options, _context, /** @type {Weather} */ wx) {
        const data = wx.forecast;
        const f = () => /** @type {Forecast} */ (data.get());
        const shown = () =>
            data.pending.get() ? null : { code: f().now.code, night: wx.night.get() };
        const failed = () => data.pending.get() && data.error.get() !== null;
        const tone_of_icon = () => {
            if (failed()) return 'warning';
            const s = shown();
            if (!s) return null;
            return condition_tone(condition(s.code, s.night).kind, s.night);
        };
        return w.row(
            [
                w.icon(() => icon_of(shown(), failed()), {
                    tone: tone_of_icon,
                    emphasis: () => (tone_of_icon() === null ? 'dim' : null),
                }),
                w.label(() => (shown() ? `${f().now.temp}°${f().unit}` : failed() ? '—' : '…'), {
                    class: 'temp',
                }),
            ],
            {
                class: condition_classes(shown),
                visible: wx.located,
                status: data,
                // Failed, the status line after it says why; the hint says how to retry.
                tooltip: {
                    title: () =>
                        shown()
                            ? tooltip_of(f(), wx.clock.get())
                            : failed()
                              ? "The weather couldn't be loaded"
                              : 'Weather: loading',
                    hints: {
                        click: () =>
                            failed() ? 'open the forecast and try again' : 'see the forecast',
                    },
                },
                dropdown: w.dropdown(() => forecast_view(wx), { class: 'weather' }),
            },
        );
    },
});

/**
 * @param {{ code: number, night: boolean } | null} shown
 * @param {boolean} failed
 */
function icon_of(shown, failed) {
    if (shown) return condition(shown.code, shown.night).icon;
    return failed ? icon.alert : null;
}

/**
 * `Berlin, State of Berlin: Partly cloudy, 12°C, feels like 9°`, over the rain outlook.
 *
 * @param {Forecast} f
 * @param {number} now
 */
export function tooltip_of(f, now) {
    const { text } = condition(f.now.code, false);
    const line = `${f.place}: ${text}, ${f.now.temp}°${f.unit}, feels like ${f.now.feels_like}°`;
    const outlook = rain_outlook(f, now);
    return outlook ? `${line}\n${outlook}` : line;
}

// The dropdown

/**
 * The forecast's dropdown content: a panel of the place, when it was updated and a refresh
 * button over the error line (from `status`), then now, details, the next hours, and three days.
 *
 * @param {Weather} wx
 */
export function forecast_view(wx) {
    const data = wx.forecast;
    const f = () => /** @type {Forecast} */ (data.get());
    const ready = () => !data.pending.get();
    const updated = () => {
        if (data.updated.pending.get()) return '';
        const ago = format.ago(/** @type {number} */ (data.updated.get()), wx.clock.get());
        return `Updated ${ago}${origin_note(f())}`;
    };
    return w.panel({
        class: 'forecast',
        title: () => (ready() ? f().place : 'Weather'),
        subtitle: updated,
        actions: [refresh_button(data)],
        status: data,
        width: 'lg',
        body: w.show(ready, () => [
            now_tile(wx, f),
            details(wx, f),
            hours_tile(wx, f),
            days_tile(f),
            w.note('Weather data by Open-Meteo.com', { xalign: 0 }),
        ]),
    });
}

/**
 * A refresh button, shown only while the last update failed: otherwise the next poll is soon
 * enough.
 *
 * @param {Weather['forecast']} data
 */
function refresh_button(data) {
    return w.icon_button(icon.refresh, {
        class: 'refresh',
        tooltip: 'Try again',
        visible: () => data.error.get() !== null,
        on_click: data.refresh,
    });
}

/**
 * ` · from your time zone` when the place is the time zone's city, a coarse guess; else nothing.
 *
 * @param {Forecast} f
 */
export function origin_note(f) {
    return f.origin === 'time_zone' ? ' · from your time zone' : '';
}

/**
 * A large icon and temperature beside the description, "Feels like" and the rain outlook, in a
 * section without a caption. Today's high and low are in the days below.
 *
 * @param {Weather} wx
 * @param {() => Forecast} f
 */
function now_tile(wx, f) {
    const code = () => ({ code: f().now.code, night: wx.night.get() });
    const outlook = derive(() => rain_outlook(f(), wx.clock.get()));
    const dry = () => (outlook.get() ?? '').startsWith('Dry');
    return w.section(null, [
        w.row(
            [
                w.icon(() => condition(code().code, code().night).icon, {
                    size: 'lg',
                    tone: () =>
                        condition_tone(condition(code().code, code().night).kind, code().night),
                }),
                w.display(() => `${f().now.temp}°`),
                w.column(
                    [
                        w.title(() => condition(f().now.code, false).text, { xalign: 0 }),
                        w.detail(() => `Feels like ${f().now.feels_like}°`, { xalign: 0 }),
                        w.label(() => outlook.get() ?? '', {
                            xalign: 0,
                            tone: () => (dry() ? null : 'info'),
                            emphasis: () => (dry() ? 'dim' : 'strong'),
                            visible: () => outlook.get() !== null,
                        }),
                    ],
                    { gap: 'xs', valign: 'center' },
                ),
            ],
            { gap: 'lg' },
        ),
    ]);
}

/**
 * Humidity, wind, UV index, and the next sunrise or sunset, in a row of panel tiles.
 *
 * @param {Weather} wx
 * @param {() => Forecast} f
 */
function details(wx, f) {
    const sun = () => next_sun(f(), wx.night.get(), wx.clock.get());
    const sun_time = () => {
        const s = sun();
        return s ? clock_time(s.at, f().timezone) : '—';
    };
    return w.row(
        [
            detail(icon.humidity, 'Humidity', () => `${f().now.humidity}%`, 'info'),
            detail(
                icon.wind,
                // Short: the four tiles share the widest one's width. The icon says "wind".
                () => `Gusts ${f().now.gusts} ${f().speed_unit}`,
                () => f().now.wind,
                null,
            ),
            detail(icon.uv, 'UV max', () => `${uv_max(f(), wx.clock.get()) ?? '—'}`, 'warning'),
            detail(
                () => (wx.night.get() ? icon.sunrise : icon.sunset),
                () => sun()?.name ?? 'Sunset',
                sun_time,
                'warning',
            ),
        ],
        { gap: 'md', homogeneous: true },
    );
}

/**
 * A tile of a detail: its icon (tinted by its meaning), the value, and the caption, centered
 * alike. The panel surface, small type for the padding.
 *
 * @param {IconRef | (() => IconRef)} image
 * @param {string | (() => string)} caption
 * @param {() => string} value
 * @param {'info' | 'warning' | null} tone
 */
function detail(image, caption, value, tone) {
    return w.column([w.icon(image, { size: 'md', tone }), w.title(value), w.caption(caption)], {
        surface: 'panel',
        size: 'sm',
        gap: 'xs',
    });
}

/**
 * Six hourly tiles from the current hour.
 *
 * @param {Weather} wx
 * @param {() => Forecast} f
 */
function hours_tile(wx, f) {
    const hours = derive(() => next_hours(f(), wx.clock.get()));
    const timezone = () => f().timezone;
    return w.section('Next hours', [
        w.row([w.each(hours, (/** @type {any} */ h) => hour_tile(h, timezone), { key: 'at' })], {
            gap: 'md',
            homogeneous: true,
        }),
    ]);
}

/**
 * The hour (`15:00`), its icon by its own day or night, temperature, and chance of rain,
 * `.likely` from 10%.
 *
 * @param {{ [K in keyof Hour]: Signal<Hour[K]> }} h
 * @param {() => string} timezone
 */
function hour_tile(h, timezone) {
    const hour_label = () => clock_time(h.at.get(), timezone());
    const which = () => ({ code: h.code.get(), night: h.night.get() });
    return w.column(
        [
            w.label(hour_label, { emphasis: 'muted' }),
            w.icon(() => condition(h.code.get(), h.night.get()).icon, {
                class: condition_classes(which),
                size: 'md',
                tone: () =>
                    condition_tone(condition(h.code.get(), h.night.get()).kind, h.night.get()),
            }),
            w.title(() => `${h.temp.get()}°`),
            chance(() => h.rain.get(), 10, { halign: 'center' }),
        ],
        { surface: 'sunken', size: 'sm', gap: 'xs' },
    );
}

/**
 * Three days in a grid: name, icon, the condition and its total, low, high, and the day's
 * highest chance of rain.
 *
 * @param {() => Forecast} f
 */
function days_tile(f) {
    const rows = derive(() =>
        f().days.map((d, i) => ({ ...d, name: day_name(d, i, f().timezone) })),
    );
    return w.section('Forecast', [
        w.grid([w.each(rows, (/** @type {any} */ d) => day_row(d), { key: 'date' })], {
            columns: 6,
            gap: 'md',
        }),
    ]);
}

/**
 * `Today`, `Tomorrow`, then the weekday in the place's time zone.
 *
 * @param {Day} d
 * @param {number} i
 * @param {string} timezone
 */
export function day_name(d, i, timezone) {
    if (i === 0) return 'Today';
    if (i === 1) return 'Tomorrow';
    return format.time(d.date, '%A', { timezone });
}

/**
 * A day's cells: the name, its icon, the condition and its total, the low and high (cool and
 * warm), and the chance of rain.
 *
 * @param {{ [K in keyof Day | 'name']: Signal<any> }} d
 */
function day_row(d) {
    const which = () => ({ code: d.code.get(), night: false });
    return [
        w.title(d.name, { xalign: 0 }),
        w.icon(() => condition(d.code.get(), false).icon, {
            class: condition_classes(which),
            size: 'md',
            tone: () => condition_tone(condition(d.code.get(), false).kind, false),
        }),
        // A long summary wraps rather than widening the dropdown.
        w.detail(d.summary, { hexpand: true, xalign: 0, max_chars: 24, wrap: true }),
        w.label(() => `${d.low.get()}°`, { xalign: 1, tone: 'info' }),
        w.label(() => `${d.high.get()}°`, { xalign: 1, tone: 'warning' }),
        chance(() => d.rain.get(), 1, { halign: 'end' }),
    ];
}

/**
 * The chance of rain after a rain icon, info once it reaches `likely` percent.
 *
 * @param {() => number} percent
 * @param {number} likely
 * @param {{ halign: 'center' | 'end' }} options
 */
function chance(percent, likely, { halign }) {
    const on = () => percent() >= likely;
    return w.row(
        [
            w.icon(icon.umbrella, {
                size: 'sm',
                tone: () => (on() ? 'info' : null),
                emphasis: () => (on() ? null : 'muted'),
            }),
            w.label(() => `${percent()}%`, {
                tone: () => (on() ? 'info' : null),
                emphasis: () => (on() ? null : 'muted'),
            }),
        ],
        { class: { likely: on }, gap: 'xs', halign },
    );
}
