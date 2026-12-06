// `bar.dropdowns` (dropdowns.md, "Built-in dropdowns"): the built-in widgets' dropdown contents,
// for reuse in a quick-settings panel or a custom widget: `dropdown: () => bar.dropdowns.mixer()`.
// Later built-ins add theirs (calendar, network, ...).
import { battery_details } from './battery.js';
import { mixer } from './mixer.js';
import { profile_segments } from './power_profile.js';

export const dropdowns = Object.freeze({
    mixer,
    battery: battery_details,
    power_profiles: profile_segments,
});
