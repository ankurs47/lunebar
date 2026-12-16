// `w.bluetooth` (builtins.md): the adapter on the bar as an icon (off, on, or connected), with how
// many devices are connected when more than one. A click opens the devices
// (bluetooth_details.js); a middle click turns Bluetooth on or off. Hidden without an adapter, and
// with `when_off: 'hide'` while it's off.

import { check, format, icon, w } from '../index.js';
import { bluetooth_details } from './bluetooth_details.js';
import { command_or_null } from './network.js';
import { service_of, service_with } from './source.js';

/**
 * @typedef {import('../svc.js').BluetoothService} BluetoothService
 * @typedef {import('../svc.js').BluetoothDevice} BluetoothDevice
 */

/** `w.bluetooth({ when_off, count, manager, source })`. */
export const bluetooth = w.define('bluetooth', {
    options: {
        when_off: check.one_of('show', 'hide'),
        count: check.boolean,
        manager: command_or_null,
        source: service_with('devices'),
    },
    fixed: ['when_off', 'count', 'manager', 'source'],
    render(_, { when_off = 'show', count = true, manager, source }) {
        const b = /** @type {BluetoothService} */ (service_of(source, 'bluetooth'));
        const n = () => connected(b).length;
        const parts = [w.icon(() => state_icon(b))];
        if (count)
            parts.push(w.label(() => String(n()), { class: 'count', visible: () => n() > 1 }));
        return w.row(parts, {
            class: { off: () => !b.powered.get(), connected: () => n() > 0 },
            emphasis: () => (b.powered.get() ? null : 'muted'),
            visible: () => b.available.get() && (when_off === 'show' || b.powered.get()),
            tooltip: {
                title: () => summary(b),
                hints: { click: 'see the devices', middle_click: 'turn Bluetooth on or off' },
            },
            on_middle_click: () => b.powered.set(!b.powered.peek()),
            dropdown: w.dropdown(() => bluetooth_details({ source, manager })),
        });
    },
});

/**
 * The connected devices.
 *
 * @param {BluetoothService} b
 * @returns {BluetoothDevice[]}
 */
export function connected(b) {
    return /** @type {BluetoothDevice[]} */ (b.devices.get()).filter((d) => d.connected.get());
}

/**
 * Off, on, or on with a device connected.
 *
 * @param {BluetoothService} b
 */
export function state_icon(b) {
    if (!b.powered.get()) return icon.bluetooth_off;
    return connected(b).length > 0 ? icon.bluetooth_connected : icon.bluetooth;
}

/**
 * "Bluetooth off", "No devices connected", "Pods · 80%", "2 devices connected: Pods, MX Master".
 *
 * @param {BluetoothService} b
 */
export function summary(b) {
    if (!b.powered.get()) return 'Bluetooth off';
    const on = connected(b);
    if (on.length === 0) return 'No devices connected';
    if (on.length === 1) {
        const [d] = on;
        const level = d.battery.get();
        return level === null ? d.name.get() : `${d.name.get()} · ${format.percent(level)}`;
    }
    return `${on.length} devices connected: ${on.map((d) => d.name.get()).join(', ')}`;
}

/** Icons for BlueZ's icon names, where one fits. */
const KIND_ICONS = /** @type {Record<string, keyof typeof icon>} */ ({
    'audio-headset': 'headset',
    'audio-headphones': 'headphones',
    'audio-card': 'speaker',
    'audio-speakers': 'speaker',
    'input-mouse': 'mouse',
    'input-keyboard': 'keyboard',
    'input-gaming': 'gamepad',
    phone: 'phone',
    'video-display': 'tv',
});

/**
 * A device's kind's icon, else Bluetooth's.
 *
 * @param {BluetoothDevice} d
 */
export function device_icon(d) {
    const name = KIND_ICONS[d.icon.get() ?? ''];
    return name ? icon[name] : icon.bluetooth;
}
