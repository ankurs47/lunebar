// The built-in default config, used when there is none or it fails at startup (config.md), and
// for the bars of a config that has no `bars`. Left: where you are (workspaces, open apps, the
// focused window); centre: when (clock, weather); right: the tray, then pills by topic (what you
// adjust, what's connected, power), then what wants attention and the way out.
import { w } from 'lunebar';

/** @type {import('lunebar').Config} */
export default {
    bars: {
        main: {
            height: 30,
            left: [w.workspaces(), w.taskbar(), w.focused_window()],
            center: [w.clock(), w.weather()],
            right: [
                w.tray(),
                w.group([w.volume(), w.brightness()]),
                w.group([w.network(), w.peripherals()]),
                w.group([w.stay_awake(), w.power_profile(), w.battery()]),
                w.notifications(),
                w.power_menu(),
            ],
            collapse: ['focused_window', 'taskbar'],
        },
    },
};
