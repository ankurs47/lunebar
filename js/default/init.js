// The built-in default config, used when there is none or it fails at startup (config.md), and
// for the bars of a config that has no `bars`. The other widgets of builtins.md's default join as
// they're built.
import { w } from 'lunebar';

/** @type {import('../lunebar/config.js').Config} */
export default {
    bars: {
        main: {
            height: 30,
            left: [w.workspaces(), w.focused_window()],
            center: [w.clock(), w.weather()],
            right: [
                w.tray(),
                w.volume(),
                w.brightness(),
                w.network(),
                w.peripherals(),
                w.power_profile(),
                w.battery(),
                w.power_menu(),
            ],
            collapse: ['focused_window'],
        },
    },
};
