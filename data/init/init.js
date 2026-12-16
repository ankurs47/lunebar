// Lunebar's config: an ES module whose default export is the config. It reloads when you save it
// or any file it imports. `lunebar check` prints its errors without starting a bar.
//
// The comment above `export default` types the config, so an editor that reads jsconfig.json
// completes and checks it; `lunebar init --types` refreshes types/ after an upgrade.
import { w } from 'lunebar';

/** @type {import('lunebar').Config} */
export default {
    bars: {
        main: {
            position: 'top',
            height: 34,
            left: [w.workspaces(), w.taskbar(), w.focused_window()],
            center: [w.clock(), w.weather()],
            right: [
                w.tray(),
                w.group([w.volume(), w.brightness()]),
                w.network(),
                w.bluetooth(),
                w.system(),
                w.group([w.stay_awake(), w.power_profile(), w.battery(), w.peripherals()]),
                w.notifications(),
                w.power_menu(),
            ],
            // Dropped in this order when the sides crowd the clock.
            collapse: ['focused_window', 'taskbar', 'system'],
        },
    },
    // A folder in themes/ here, or a built-in theme.
    theme: 'default',
};
