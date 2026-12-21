// `w.peripherals` (builtins.md): the batteries of the devices around the computer (mouse,
// keyboard, headset) behind one fixed icon, so it reads as "your devices", not as one of them.
// The icon, a `w.meter` of the lowest level without its text, reads the low levels' tone (and
// success while any device charges); the tooltip lists every level, and the
// dropdown (`bar.dropdowns.peripherals`) lists the devices with their icons. Hidden without any.

import { check, format, icon, tone, w } from '../lunebar/api.js';
import { service_of, service_with } from './source.js';

/**
 * @typedef {import('../lunebar/services/svc.js').BatteryService} BatteryService
 * @typedef {import('../lunebar/services/svc.js').Battery} Battery
 */

/** `w.peripherals({ warning, critical, source })`. */
export const peripherals = w.define('peripherals', {
    options: { warning: check.number, critical: check.number, source: service_with('devices') },
    fixed: ['warning', 'critical', 'source'],
    render(_, { warning = 20, critical = 10, source }) {
        const b = /** @type {BatteryService} */ (service_of(source, 'battery'));
        // The lowest device not charging sets the tint; with none, nothing is low.
        const lowest = () => {
            const shown = devices_of(b)
                .map(draining)
                .filter((p) => p !== null);
            return shown.length > 0 ? Math.min(...shown) : null;
        };
        const low = tone(lowest, { warning, danger: critical }, { below: true });
        const any_charging = () => devices_of(b).some(charging);
        return w.meter(icon.devices, lowest, {
            format: false,
            // A low device shows low even while another charges.
            tone: () => low.get() ?? (any_charging() ? 'success' : null),
            visible: () => devices_of(b).length > 0,
            tooltip: () => devices_of(b).map(device_tooltip).join('\n'),
            dropdown: w.dropdown(() => peripherals_list({ source, warning, critical })),
        });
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

/** @param {Battery} d */
const charging = (d) => d.state.get() === 'charging';

/**
 * Its level, which can be low, or null while charging (a wireless mouse reports "full" without
 * being plugged in, so only charging counts as plugged).
 *
 * @param {Battery} d
 * @returns {number | null}
 */
function draining(d) {
    return charging(d) ? null : d.percent.get();
}

/**
 * "Logitech G305 100%", "· charging".
 *
 * @param {Battery} d
 */
export function device_tooltip(d) {
    const state = charging(d) ? ' · charging' : '';
    return `${device_name(d)} ${format.percent(d.percent.get())}${state}`;
}

/**
 * The dropdown's content: each device's icon, name and level, in a section.
 *
 * @param {{ source?: BatteryService, warning?: number, critical?: number }} [options]
 *   `source`: a service in place of `svc.battery`; `warning` and `critical` tint a row at or
 *   below them, 20 and 10
 */
export function peripherals_list({ source, warning = 20, critical = 10 } = {}) {
    const b = /** @type {BatteryService} */ (service_of(source, 'battery'));
    const row_of = (/** @type {Battery} */ d) => device_row(d, warning, critical);
    return w.section('Devices', [w.each(() => devices_of(b), row_of)], { min_width: 240 });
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
    return name ? icon[name] : icon.battery(d.percent.get(), { charging: charging(d) });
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
 * A device's icon, its name and its level; the icon reads its meaning: success while charging,
 * else the low levels' tone.
 *
 * @param {Battery} d
 * @param {number} warning
 * @param {number} critical
 */
function device_row(d, warning, critical) {
    const low = tone(() => draining(d), { warning, danger: critical }, { below: true });
    return w.row(
        [
            w.icon(() => device_icon(d), {
                // A charging device has no low level (draining), so it reads success; else the low tone.
                tone: () => low.get() ?? (charging(d) ? 'success' : null),
            }),
            w.label(() => device_name(d), {
                xalign: 0,
                hexpand: true,
                max_chars: 30,
            }),
            w.label(() => format.percent(d.percent.get()), { xalign: 1, emphasis: 'dim' }),
        ],
        { class: 'device', gap: 'lg' },
    );
}
