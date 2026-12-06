// `w.battery` (builtins.md): the laptop battery's icon and percent, its state as classes, and a
// tooltip with the time left or to full. No dropdown. Hidden without a laptop battery; the other
// devices' batteries are `w.peripherals`, the power profile `w.power_profile`.
import { icon } from '../icons/icon.js';
import { svc } from '../svc.js';
import { row } from '../widgets/box.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { boolean, callback, fixed, number } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { format_percent } from './mixer.js';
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
        const current = () => charge(b);
        const classes = {
            charging: () => b.state.get() === 'charging',
            full: () => b.state.get() === 'full',
            plugged: () => !b.on_battery.get(),
            warning: () => low(current(), warning) && !low(current(), critical),
            critical: () => low(current(), critical),
        };
        const shown = () =>
            icon.battery(b.percent.get(), { charging: b.state.get() === 'charging' });
        const text = () => (format ? String(format(current())) : format_percent(b.percent.get()));
        const parts = [icon_widget(shown)];
        if (percent || format) parts.push(label(text, { class: 'percent', xalign: 0 }));
        return {
            child: row(parts, { class: classes }),
            props: { visible: b.available, tooltip: () => summary(current()) },
        };
    },
});

/**
 * At or below `limit` and running on its battery.
 *
 * @param {Charge} c
 * @param {number} limit
 */
function low(c, limit) {
    return c.on_battery && c.percent <= limit;
}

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

/**
 * `seconds` as "2 h 10 min", "40 min" or "1 h".
 *
 * @param {number} seconds
 */
export function format_duration(seconds) {
    const minutes = Math.max(1, Math.round(seconds / 60));
    const [h, m] = [Math.floor(minutes / 60), minutes % 60];
    if (h === 0) return `${m} min`;
    return m === 0 ? `${h} h` : `${h} h ${m} min`;
}
