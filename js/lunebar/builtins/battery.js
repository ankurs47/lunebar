// `w.battery` (builtins.md): the laptop battery's icon and percent, its state as classes, and a
// tooltip with the time left or to full. Without a laptop battery it shows the peripheral with
// the lowest charge (a desktop's mouse), and hides only when there is no battery at all. Its dropdown
// (`bar.dropdowns.battery`) shows the charge large, the state, time and rate, the power profile
// picker, and the other devices' batteries (mouse, keyboard, headset).
import { icon } from '../icons/icon.js';
import { svc } from '../svc.js';
import { column, row } from '../widgets/box.js';
import { dropdown } from '../widgets/dropdown.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { boolean, callback, fixed, number } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { format_percent } from './mixer.js';
import { profile_segments } from './power_profile.js';
import { escape_markup, service_with } from './windows.js';

/**
 * @typedef {import('../svc.js').BatteryService} BatteryService
 * @typedef {import('../svc.js').Battery} Battery
 *
 * @typedef {object} Charge the battery's current values, as `format` gets them
 * @property {number} percent
 * @property {string | null} state
 * @property {boolean} on_battery
 * @property {number} time_to_empty
 * @property {number} time_to_full
 * @property {number} rate
 *
 * @typedef {object} BatteryOptions
 * @property {BatteryService} [source] a service in place of `svc.battery`
 * @property {import('../svc.js').PowerService} [power] a service in place of `svc.power`, for
 *   the profile picker
 */

/** `w.battery({ warning, critical, percent, format, peripherals, source })`. */
export const battery = builtin({
    type: 'battery',
    options: {
        warning: fixed(number),
        critical: fixed(number),
        percent: fixed(boolean),
        format: fixed(callback),
        peripherals: fixed(boolean),
        source: fixed(service_with('percent')),
    },
    render({ warning = 20, critical = 10, percent = true, format, peripherals = true, source }) {
        const b = /** @type {BatteryService} */ (source ?? svc.battery);
        // Without a laptop battery, the peripheral with the lowest charge stands in for it.
        const device = () => (b.available.get() || !peripherals ? null : lowest(others_of(b)));
        const current = () => {
            const d = device();
            return d ? peripheral_charge(d) : charge(b);
        };
        const low = (/** @type {number} */ limit) => {
            const c = current();
            return c.on_battery && c.percent <= limit;
        };
        const classes = {
            charging: () => current().state === 'charging',
            full: () => current().state === 'full',
            plugged: () => !current().on_battery,
            warning: () => low(warning) && !low(critical),
            critical: () => low(critical),
            peripheral: () => device() !== null,
        };
        const shown = () => {
            const d = device();
            if (d) return device_icon(d);
            return icon.battery(b.percent.get(), { charging: b.state.get() === 'charging' });
        };
        const text = () => (format ? String(format(current())) : format_percent(current().percent));
        const parts = [icon_widget(shown)];
        if (percent || format) parts.push(label(text, { class: 'percent', xalign: 0 }));
        return {
            child: row(parts, { class: classes }),
            props: {
                visible: () => b.available.get() || (peripherals && others_of(b).length > 0),
                tooltip: () => (b.available.get() ? summary(charge(b)) : levels(others_of(b))),
                dropdown: dropdown(() => battery_details({ source })),
            },
        };
    },
});

/**
 * The batteries other than the laptop's: mouse, keyboard, headset, ...
 *
 * @param {BatteryService} b
 * @returns {Battery[]}
 */
function others_of(b) {
    return /** @type {Battery[]} */ (b.devices.get()).filter((d) => d.kind.get() !== 'battery');
}

/**
 * The device with the lowest known charge, or the first when none is known; null for none.
 *
 * @param {Battery[]} devices
 */
export function lowest(devices) {
    const known = devices.filter((d) => Number.isFinite(d.percent.get()));
    const by_charge = (/** @type {Battery} */ a, /** @type {Battery} */ b) =>
        a.percent.get() - b.percent.get();
    return [...known].sort(by_charge)[0] ?? devices[0] ?? null;
}

/**
 * A peripheral's values as a `Charge`: it runs on its battery unless charging (a wireless mouse
 * reports "full" at 100% without being plugged in).
 *
 * @param {Battery} d
 * @returns {Charge}
 */
function peripheral_charge(d) {
    const state = d.state.get();
    return {
        percent: d.percent.get(),
        state,
        on_battery: state !== 'charging',
        time_to_empty: Number.NaN,
        time_to_full: Number.NaN,
        rate: Number.NaN,
    };
}

/**
 * "Logitech G305 100% · MX Keys 35%", as tooltip markup: models are escaped ("B&O").
 *
 * @param {Battery[]} devices
 */
export function levels(devices) {
    const level = (/** @type {Battery} */ d) =>
        `${escape_markup(device_name(d))} ${format_percent(d.percent.get())}`;
    return devices.map(level).join(' · ');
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
 * "Battery 54% · 2 h 10 min left", "· full in 40 min", "Battery full".
 *
 * @param {Charge} c
 */
export function summary(c) {
    const status = state_text(c);
    return c.state === 'full' ? 'Battery full' : `Battery ${format_percent(c.percent)} · ${status}`;
}

/**
 * The state and the time it gives: "2 h 10 min left", "full in 40 min", "charging", ...
 *
 * @param {Charge} c
 */
function state_text(c) {
    switch (c.state) {
        case 'full':
            return 'full';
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

/**
 * The dropdown's content.
 *
 * @param {BatteryOptions} [options]
 */
export function battery_details({ source, power } = {}) {
    const b = source ?? svc.battery;
    const rate = () => {
        const r = /** @type {number} */ (b.rate.get());
        return Number.isFinite(r) && r > 0 ? `${r.toFixed(1)} W` : '';
    };
    const status = () => {
        const text = state_text(charge(b));
        return text.charAt(0).toUpperCase() + text.slice(1);
    };
    const others = () => others_of(b);
    return column(
        [
            row(
                [
                    label(() => format_percent(b.percent.get()), { class: 'charge', xalign: 0 }),
                    column([
                        label(status, { class: 'status', xalign: 0 }),
                        label(rate, { class: 'rate', xalign: 0, visible: () => rate() !== '' }),
                    ]),
                ],
                { class: 'summary', visible: b.available },
            ),
            section(
                'Power profile',
                'profile',
                () => (power ?? svc.power).profiles.get().length > 0,
                [profile_segments({ source: power })],
            ),
            section('Devices', 'devices', () => others().length > 0, [each(others, device_row)]),
        ],
        { class: 'battery_details' },
    );
}

/**
 * One part of the dropdown: its caption over its rows.
 *
 * @param {string} name
 * @param {string} kind its class
 * @param {() => boolean} visible
 * @param {unknown[]} rows
 */
function section(name, kind, visible, rows) {
    return column([caption(name), ...rows], { class: `section ${kind}`, visible });
}

/** @param {string} text */
function caption(text) {
    return label(text, { class: 'caption', xalign: 0 });
}

/** Icons for the kinds UPower names, where one fits better than a battery. */
const KIND_ICONS = /** @type {Record<string, keyof typeof icon>} */ ({
    mouse: 'mouse',
    keyboard: 'keyboard',
    headset: 'headset',
    headphones: 'headphones',
    phone: 'phone',
    gaming_input: 'gamepad',
    speakers: 'speaker',
});

/**
 * A device's kind's icon, or a battery for its charge where no kind fits.
 *
 * @param {Battery} d
 */
function device_icon(d) {
    const name = KIND_ICONS[d.kind.get()];
    return name
        ? icon[name]
        : icon.battery(d.percent.get(), { charging: d.state.get() === 'charging' });
}

/**
 * Its model, or its kind in words.
 *
 * @param {Battery} d
 */
function device_name(d) {
    return d.name.get() ?? String(d.kind.get()).replaceAll('_', ' ');
}

/**
 * A device's icon, its name and its percent.
 *
 * @param {Battery} d
 */
function device_row(d) {
    return row(
        [
            icon_widget(() => device_icon(d)),
            label(() => device_name(d), { class: 'name', xalign: 0, hexpand: true, max_chars: 30 }),
            label(() => format_percent(d.percent.get()), { class: 'percent', xalign: 1 }),
        ],
        { class: { device: true, charging: () => d.state.get() === 'charging' } },
    );
}
