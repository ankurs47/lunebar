// `bar.dropdowns` (dropdowns.md, "Built-in dropdowns"): the built-in widgets' dropdown contents,
// and their parts, for reuse in a quick-settings panel or a custom widget:
// `dropdown: () => bar.dropdowns.mixer()`. Later built-ins add theirs (calendar, bluetooth, ...).
// Each checks its options, as any public call does.
import { check_options } from '../arguments.js';
import { any, boolean, command, number } from '../checks.js';
import { mixer } from './mixer.js';
import { network_connection } from './network_connection.js';
import { network_details } from './network_details.js';
import { peripherals_list } from './peripherals.js';
import { profile_segments } from './power_profile.js';
import { vpn_profiles } from './vpn_profiles.js';
import { wifi_networks } from './wifi_networks.js';

/**
 * `make`, as `bar.dropdowns.<name>(options)`: its options checked first.
 *
 * @template {Record<string, unknown>} O
 * @template R
 * @param {string} name
 * @param {(options: O) => R} make
 * @param {Record<string, import('../checks.js').Check>} checks
 * @returns {(options?: O) => R}
 */
function checked(name, make, checks) {
    const all = { source: any, ...checks };
    // Checked: only the keys `make` takes, each of its type.
    return (options) =>
        make(/** @type {O} */ (check_options(`bar.dropdowns.${name}`, all, options ?? {})));
}

export const dropdowns = Object.freeze({
    mixer: checked('mixer', mixer, { streams: boolean, inputs: boolean }),
    network: checked('network', network_details, {
        editor: (v) => (v === null ? null : command(v)),
    }),
    network_connection: checked('network_connection', network_connection, {}),
    vpn_profiles: checked('vpn_profiles', vpn_profiles, { exclusive: boolean }),
    wifi_networks: checked('wifi_networks', wifi_networks, {}),
    peripherals: checked('peripherals', peripherals_list, { warning: number, critical: number }),
    power_profiles: checked('power_profiles', profile_segments, {}),
});
