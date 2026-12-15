// The built-in default config, used when there is none or it fails at startup (config.md), and
// for the bars of a config that has no `bars`. Left: where you are (workspaces, open apps, the
// focused window); centre: when (clock, weather); right: the tray, then pills by topic (sound and
// picture, connectivity, power), then what wants attention and the way out.
import { w } from 'lunebar';

/** @type {import('lunebar').Config} */
export default {
    bars: {
        main: {
            height: 34,
            left: [w.workspaces(), w.taskbar(), w.focused_window()],
            center: [w.clock(), w.weather()],
            right: [
                w.tray(),
                w.media(),
                w.group([w.volume(), w.brightness()]),
                w.network(),
                w.group([w.stay_awake(), w.power_profile(), w.battery(), w.peripherals()]),
                w.notifications(),
                w.power_menu(),
            ],
            collapse: ['focused_window', 'taskbar', 'media'],
        },
    },
};
