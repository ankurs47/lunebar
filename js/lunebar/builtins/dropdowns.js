// `bar.dropdowns` (dropdowns.md, "Built-in dropdowns"): the built-in widgets' dropdown contents,
// for reuse in a quick-settings panel or a custom widget: `dropdown: () => bar.dropdowns.mixer()`.
// Later built-ins add theirs (calendar, network, ...).
import { mixer } from './mixer.js';

export const dropdowns = Object.freeze({ mixer });
