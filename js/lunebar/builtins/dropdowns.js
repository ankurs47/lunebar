// `bar.dropdowns` (dropdowns.md, "Built-in dropdowns"): the built-in widgets' dropdown contents,
// and their parts, for reuse in a quick-settings panel or a custom widget:
// `dropdown: () => bar.dropdowns.mixer()`. Later built-ins add theirs (calendar, bluetooth, ...).
import { mixer } from './mixer.js';
import {
    network_connection,
    network_details,
    vpn_profiles,
    wifi_networks,
} from './network_details.js';
import { peripherals_list } from './peripherals.js';
import { profile_segments } from './power_profile.js';

export const dropdowns = Object.freeze({
    mixer,
    network: network_details,
    network_connection,
    vpn_profiles,
    wifi_networks,
    peripherals: peripherals_list,
    power_profiles: profile_segments,
});
