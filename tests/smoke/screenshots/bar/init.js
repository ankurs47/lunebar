// The bar's own looks under base.css: workspaces, labels, buttons, a group and meters in their
// states. Nothing here changes with time or the machine, so each run draws the same pixels.
import { icon, state, w } from 'lunebar';

/** A fixed laptop battery, in place of UPower. */
const battery = (percent, battery_state, on_battery) => ({
    available: state(true),
    percent: state(percent),
    state: state(battery_state),
    on_battery: state(on_battery),
    time_to_empty: state(null),
    time_to_full: state(null),
    rate: state(null),
});

export default {
    bars: {
        main: {
            left: [w.workspaces(), w.label('Lunebar')],
            center: [
                w.button([icon.wifi(70), 'Button'], { on_click: () => {} }),
                w.toggle(state(true), { label: 'On' }),
            ],
            right: [
                w.group([
                    w.meter(icon.volume(60), state(60)),
                    w.battery({ name: 'charging', source: battery(80, 'charging', false) }),
                    w.battery({ name: 'warning', source: battery(15, 'discharging', true) }),
                    w.battery({ name: 'critical', source: battery(5, 'discharging', true) }),
                ]),
            ],
        },
    },
};
