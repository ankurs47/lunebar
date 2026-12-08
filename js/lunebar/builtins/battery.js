// `w.battery` (builtins.md): the laptop battery's icon and percent as a `w.meter`, its state as
// classes (low ones only on battery, so not the meter's `levels`), and a
// tooltip with the time left or to full. No dropdown. Hidden without a laptop battery; the other
// devices' batteries are `w.peripherals`, the power profile `w.power_profile`.

import { boolean, callback, number } from '../checks.js';
import { duration as format_duration, percent as format_percent } from '../format.js';
import { icon } from '../icons/icon.js';
import { levels } from '../levels.js';
import { Derive } from '../signal.js';
import { svc } from '../svc.js';
import { meter } from '../widgets/meter.js';
import { fixed } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { service_with } from './windows.js';

/**
 * @typedef {import('../svc.js').BatteryService} BatteryService
 *
 * @typedef {object} Charge the battery's current values, as `format` gets them
 * @property {number} percent
 * @property {string | null} state
 * @property {boolean} on_battery
 * @property {number} time_to_empty
 * @property {number} time_to_full
 * @property {number} rate
 */

/** `w.battery({ warning, critical, percent, format, source })`. */
export const battery = builtin({
    type: 'battery',
    options: {
        warning: fixed(number),
        critical: fixed(number),
        percent: fixed(boolean),
        format: fixed(callback),
        source: fixed(service_with('percent')),
    },
    render({ warning = 20, critical = 10, percent = true, format, source }) {
        const b = /** @type {BatteryService} */ (source ?? svc.battery);
        const charging = () => b.state.get() === 'charging';
        // Low only matters on the battery, so the levels see no value while plugged in.
        const draining = new Derive(() => (b.on_battery.get() ? b.percent.get() : null));
        const classes = {
            charging,
            full: () => b.state.get() === 'full',
            plugged: () => !b.on_battery.get(),
            ...levels(draining, { warning, critical }, { below: true }),
        };
        const shown = () => icon.battery(b.percent.get(), { charging: charging() });
        const text = format ? () => String(format(charge(b))) : percent && 'percent';
        return {
            child: meter(shown, b.percent, { format: text, class: classes }),
            props: { visible: b.available, tooltip: () => summary(charge(b)) },
        };
    },
});

/**
 * The battery's current values; reading them subscribes the computation running now.
 *
 * @param {BatteryService} b
 * @returns {Charge}
 */
function charge(b) {
    return {
        percent: b.percent.get(),
        state: b.state.get(),
        on_battery: b.on_battery.get(),
        time_to_empty: b.time_to_empty.get(),
        time_to_full: b.time_to_full.get(),
        rate: b.rate.get(),
    };
}

/**
 * "Battery 54% · 2 h 10 min left", "· full in 40 min", "Battery full", with the draw in watts
 * where UPower knows it.
 *
 * @param {Charge} c
 */
export function summary(c) {
    if (c.state === 'full') return 'Battery full';
    const rate = Number.isFinite(c.rate) && c.rate > 0 ? ` · ${c.rate.toFixed(1)} W` : '';
    return `Battery ${format_percent(c.percent)} · ${state_text(c)}${rate}`;
}

/**
 * The state and the time it gives: "2 h 10 min left", "full in 40 min", "charging", ...
 *
 * @param {Charge} c
 */
function state_text(c) {
    switch (c.state) {
        case 'charging':
            return Number.isFinite(c.time_to_full)
                ? `full in ${format_duration(c.time_to_full)}`
                : 'charging';
        case 'not_charging':
            return 'plugged in, not charging';
        case 'empty':
            return 'empty';
        case 'discharging':
            return Number.isFinite(c.time_to_empty)
                ? `${format_duration(c.time_to_empty)} left`
                : 'on battery';
        default:
            return c.on_battery ? 'on battery' : 'plugged in';
    }
}
