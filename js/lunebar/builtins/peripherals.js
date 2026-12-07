// `w.peripherals` (builtins.md): the batteries of the devices around the computer (mouse,
// keyboard, headset) behind one fixed icon, so it reads as "your devices", not as one of them.
// The icon turns yellow or red while any device is low; the tooltip lists every level, and the
// dropdown (`bar.dropdowns.peripherals`) lists the devices with their icons. Hidden without any.
import { percent as format_percent } from '../format.js';
import { icon } from '../icons/icon.js';
import { svc } from '../svc.js';
import { column, row } from '../widgets/box.js';
import { dropdown } from '../widgets/dropdown.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { fixed, number } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { escape_markup, service_with } from './windows.js';

/**
 * @typedef {import('../svc.js').BatteryService} BatteryService
 * @typedef {import('../svc.js').Battery} Battery
 */

/** `w.peripherals({ warning, critical, source })`. */
export const peripherals = builtin({
    type: 'peripherals',
    options: {
        warning: fixed(number),
        critical: fixed(number),
        source: fixed(service_with('devices')),
    },
    render({ warning = 20, critical = 10, source }) {
        const b = /** @type {BatteryService} */ (source ?? svc.battery);
        const any_at = (/** @type {number} */ limit) => devices_of(b).some((d) => low(d, limit));
        const classes = {
            warning: () => any_at(warning) && !any_at(critical),
            critical: () => any_at(critical),
            charging: () => devices_of(b).some((d) => d.state.get() === 'charging'),
        };
        return {
            child: row([icon_widget(icon.devices)], { class: classes }),
            props: {
                visible: () => devices_of(b).length > 0,
                tooltip: () => devices_of(b).map(device_tooltip).join('\n'),
                dropdown: dropdown(() => peripherals_list({ source, warning, critical })),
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
function devices_of(b) {
    return /** @type {Battery[]} */ (b.devices.get()).filter((d) => d.kind.get() !== 'battery');
}

/**
 * At or below `limit` and not charging (a wireless mouse reports "full" without being plugged in,
 * so only charging counts as plugged).
 *
 * @param {Battery} d
 * @param {number} limit
 */
function low(d, limit) {
    return d.state.get() !== 'charging' && d.percent.get() <= limit;
}

/**
 * "Logitech G305 100%", "· charging", as tooltip markup: models are escaped ("B&O").
 *
 * @param {Battery} d
 */
export function device_tooltip(d) {
    const charging = d.state.get() === 'charging' ? ' · charging' : '';
    return `${escape_markup(device_name(d))} ${format_percent(d.percent.get())}${charging}`;
}

/**
 * The dropdown's content: each device's icon, name and level.
 *
 * @param {{ source?: BatteryService, warning?: number, critical?: number }} [options]
 *   `source`: a service in place of `svc.battery`; `warning` and `critical` tint a row at or
 *   below them, 20 and 10
 */
export function peripherals_list({ source, warning = 20, critical = 10 } = {}) {
    const b = source ?? svc.battery;
    const row_of = (/** @type {Battery} */ d) => device_row(d, warning, critical);
    return column([caption('Devices'), each(() => devices_of(b), row_of)], {
        class: 'peripherals_list',
    });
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
 * A device's icon, its name and its level, tinted while low or charging.
 *
 * @param {Battery} d
 * @param {number} warning
 * @param {number} critical
 */
function device_row(d, warning, critical) {
    return row(
        [
            icon_widget(() => device_icon(d)),
            label(() => device_name(d), { class: 'name', xalign: 0, hexpand: true, max_chars: 30 }),
            label(() => format_percent(d.percent.get()), { class: 'percent', xalign: 1 }),
        ],
        {
            class: {
                device: true,
                charging: () => d.state.get() === 'charging',
                warning: () => low(d, warning) && !low(d, critical),
                critical: () => low(d, critical),
            },
        },
    );
}
