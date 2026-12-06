// `bar.dropdowns` (dropdowns.md, "Built-in dropdowns"): the built-in widgets' dropdown contents,
// for reuse in a quick-settings panel or a custom widget: `dropdown: () => bar.dropdowns.mixer()`.
// Later built-ins add theirs (calendar, network, ...).
import { mixer } from './mixer.js';
import { peripherals_list } from './peripherals.js';
import { profile_segments } from './power_profile.js';

export const dropdowns = Object.freeze({
    mixer,
    peripherals: peripherals_list,
    power_profiles: profile_segments,
});
