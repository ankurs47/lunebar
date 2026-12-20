// `bar.dropdowns` (dropdowns.md, "Built-in dropdowns"): the built-in widgets' dropdown contents,
// and their parts, for reuse in a quick-settings panel or a custom widget:
// `dropdown: () => bar.dropdowns.mixer()`.
// Each checks its options, as any public call does. Not a built-in itself, but the API's own
// wrapping of them, so it sits beside index.js; it's imported last, with them.
import { check_options } from './arguments.js';
import { bluetooth_details } from './builtins/bluetooth_details.js';
import { bluetooth_devices, bluetooth_nearby } from './builtins/bluetooth_devices.js';
import { brightness_list } from './builtins/brightness.js';
import { calendar, weekday_check } from './builtins/calendar.js';
import { media_card } from './builtins/media.js';
import { mixer } from './builtins/mixer.js';
import { network_connection } from './builtins/network_connection.js';
import { network_details } from './builtins/network_details.js';
import { notification_centre } from './builtins/notification_centre.js';
import { peripherals_list } from './builtins/peripherals.js';
import { power_actions, OPTIONS as power_menu_options } from './builtins/power_menu.js';
import { profile_choices } from './builtins/power_profile.js';
import { quick_settings_panel } from './builtins/quick_settings.js';
import { sensors_list } from './builtins/sensors_list.js';
import { history_check } from './builtins/system.js';
import { system_details } from './builtins/system_details.js';
import { vpn_profiles } from './builtins/vpn_profiles.js';
import { forecast, OPTIONS as weather_options } from './builtins/weather_data.js';
import { forecast_view } from './builtins/weather_forecast.js';
import { wifi_networks } from './builtins/wifi_networks.js';
import { any, boolean, command, list_of, number, string } from './checks.js';
import { time_zone } from './format.js';

/**
 * `make`, as `bar.dropdowns.<name>(options)`: its options checked first.
 *
 * @template {Record<string, unknown>} O
 * @template R
 * @param {string} name
 * @param {(options: O) => R} make
 * @param {Record<string, import('./checks.js').Check>} checks
 * @returns {(options?: O) => R}
 */
function checked(name, make, checks) {
    const all = { source: any, ...checks };
    // Checked: only the keys `make` takes, each of its type.
    return (options) =>
        make(/** @type {O} */ (check_options(`bar.dropdowns.${name}`, all, options ?? {})));
}

/**
 * `bar.dropdowns.<name>(options)`: the built-in dropdowns' content, to open from your own widget:
 * `w.icon(bar.icon.wifi(60), { dropdown: bar.dropdowns.network() })`.
 */
export const dropdowns = Object.freeze({
    bluetooth: checked('bluetooth', bluetooth_details, {
        manager: (v) => (v === null ? null : command(v)),
    }),
    bluetooth_devices: checked('bluetooth_devices', bluetooth_devices, {}),
    bluetooth_nearby: checked('bluetooth_nearby', bluetooth_nearby, {}),
    brightness: checked('brightness', brightness_list, {}),
    calendar: checked('calendar', calendar, {
        week_numbers: boolean,
        seconds: boolean,
        first_weekday: weekday_check,
        timezone: time_zone,
    }),
    media: checked('media', media_card, {}),
    mixer: checked('mixer', mixer, { streams: boolean, inputs: boolean, flat: boolean }),
    network: checked('network', network_details, {
        editor: (v) => (v === null ? null : command(v)),
    }),
    network_connection: checked('network_connection', network_connection, {}),
    notifications: checked('notifications', notification_centre, {}),
    vpn_profiles: checked('vpn_profiles', vpn_profiles, { exclusive: boolean }),
    wifi_networks: checked('wifi_networks', wifi_networks, {}),
    peripherals: checked('peripherals', peripherals_list, { warning: number, critical: number }),
    power_menu: checked('power_menu', power_actions, { commands: power_menu_options.commands }),
    power_profiles: checked('power_profiles', profile_choices, {}),
    quick_settings: checked('quick_settings', quick_settings_panel, {}),
    sensors: checked('sensors', sensors_list, {
        readings: list_of(string, 'a list of reading ids'),
    }),
    system: checked('system', system_details, {
        sensors: any,
        history: history_check,
        warning: any,
        readings: list_of(string, 'a list of reading ids'),
        extra: list_of(any, 'a list of sections'),
    }),
    // Its own forecast, fetched while it's open; `w.weather`'s dropdown shares the bar's.
    weather: checked('weather', (options) => forecast_view(forecast(options)), weather_options),
});
