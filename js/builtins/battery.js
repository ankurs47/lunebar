// `w.battery` (builtins.md): the laptop battery's icon and percent as a `w.meter`, its tone from
// `bar.tone` (the low ones only on battery), and a tooltip with the time left or to full. No
// dropdown. Hidden without a laptop battery; the other devices' batteries are `w.peripherals`,
// the power profile `w.power_profile`.

import { check, format, icon, tone, w } from '../lunebar/api.js';
import { service_of, service_with } from './source.js';

/**
 * @typedef {import('../lunebar/services/svc.js').BatteryService} BatteryService
 *
 * @typedef {object} Charge the battery's current values, as `format` gets them
 * @property {number | null} percent
 * @property {string | null} state
 * @property {boolean} on_battery
 * @property {number | null} time_to_empty
 * @property {number | null} time_to_full
 * @property {number | null} rate
 */

/** `w.battery({ warning, critical, percent, format, source })`. */
export const battery = w.define('battery', {
    options: {
        warning: check.number,
        critical: check.number,
        percent: check.boolean,
        format: check.callback,
        source: service_with('percent'),
    },
    fixed: ['warning', 'critical', 'percent', 'format', 'source'],
    render(_, { warning = 20, critical = 10, percent = true, format: text_of, source }) {
        const b = /** @type {BatteryService} */ (service_of(source, 'battery'));
        // Low only matters on the battery, so the tone sees no value while plugged in. The
        // option names the threshold, the tone names its meaning: `critical` is `danger`.
        const draining = () => (b.on_battery.get() ? b.percent.get() : null);
        const low = tone(draining, { warning, danger: critical }, { below: true });
        const charging = () => b.state.get() === 'charging';
        const shown = () => icon.battery(b.percent.get(), { charging: charging() });
        const text = text_of ? () => String(text_of(charge(b))) : percent && 'percent';
        return w.meter(shown, b.percent, {
            format: text,
            value_chars: percent ? 4 : undefined,
            class: { plugged: () => !b.on_battery.get() },
            // Green on AC (charging or not), else the low levels' meaning.
            tone: () => (b.on_battery.get() ? low.get() : 'success'),
            visible: b.available,
            tooltip: () => summary(charge(b)),
        });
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
    const rate = c.rate !== null && c.rate > 0 ? ` · ${c.rate.toFixed(1)} W` : '';
    return `Battery ${format.percent(c.percent)} · ${state_text(c)}${rate}`;
}

/**
 * The state and the time it gives: "2 h 10 min left", "full in 40 min", "charging", ...
 *
 * @param {Charge} c
 */
function state_text(c) {
    switch (c.state) {
        case 'charging':
            return c.time_to_full !== null
                ? `full in ${format.duration(c.time_to_full)}`
                : 'charging';
        case 'not_charging':
            return 'plugged in, not charging';
        case 'empty':
            return 'empty';
        case 'discharging':
            return c.time_to_empty !== null
                ? `${format.duration(c.time_to_empty)} left`
                : 'on battery';
        default:
            return c.on_battery ? 'on battery' : 'plugged in';
    }
}
