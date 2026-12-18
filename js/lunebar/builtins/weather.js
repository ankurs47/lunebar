// `w.weather` (builtins.md): the condition's icon and the temperature from Open-Meteo, and a
// forecast dropdown (`bar.dropdowns.weather`): the place, now, its details, the next six hours and
// three days. Without a `location` it follows `svc.location`, naming a GeoClue fix through
// OpenStreetMap's Nominatim (once per move) and a time-zone guess by the zone's city; hidden
// without a location. The data is in weather_data.js, the dropdown in weather_forecast.js.
import { icon, w } from '../index.js';
import { condition, condition_classes, condition_tone, forecast, OPTIONS } from './weather_data.js';
import { forecast_view, rain_outlook } from './weather_forecast.js';

/** @typedef {import('./weather_data.js').Forecast} Forecast */
/** @typedef {import('./weather_data.js').Kind} Kind */
/** @typedef {import('./weather_data.js').Weather} Weather */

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
